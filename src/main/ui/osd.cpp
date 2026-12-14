#include "main/ui/osd.h"

#include <cstdarg>
#include <cstdio>
#include <string.h>
#ifdef __MWERKS__
#include <gf/gf_camera.h>
#include <gf/gf_heap_manager.h>
#include <gf/gf_memory_pool.h>
#include <memory.h>
#include "shared/game/frame.h"
#include "shared/game/heap.h"
#include "shared/game/mem.h"
#endif

#include "main/extra.h"
#include "main/game/fighters.h"
#include "main/game/freeze.h"
#include "main/game/replay_takeover.h"
#include "main/game/tracker.h"
#include "main/gfx/text.h"
#include "main/record/record.h"
#include "main/settings.h"
#include "main/ui/hud_layout.h"
#include "main/ui/osd_theme_core.h"
#define TM_DEFINE_STATE_COLORS_MAIN 1
#include "main/ui/state_colors.h"
#include "main/ui/style.h"
#include "shared/game/scene.h"
#include "shared/log.h"

// Per-player OSD stacks supporting Pinned (default: stable per-tech slots with
// instant in-place refresh) and Rolling (chronological FIFO with same-hitlag
// multihit SDI coalescing). Smoked obsidian plates + crisp 1px drop-shadow text
// + clean 3px bottom countdown strip (zero vertical side bars), <=2f entry, and
// monotonic final-20f dissolve. Placement geometry lives in osd_place.h.
namespace tm {
namespace osd {
    enum {
        kEnterFrames = 2,
        kGlideFrames = 7,
        kFadeFrames = 20,
        kExitFrames = 4,
        kSdiCoalesceFrames = 20
    };
    static const float kStrip = 3.0f;
    static const float kTextCap = 9.0f;
    static const float kLinePitch = 13.5f;
    // 5 px margin each side inside the 114 px card; wider lines scale down.
    static const float kTextWidth = 104.0f;
    static const gfx::Rgba kShadow = 0x000000E0u;

    static int s_position = kPositionSides;
    static u32 s_seq = 0;
    static bool s_autoFadeSuppress = false;
#ifdef __MWERKS__
    static u32 s_occFrame = 0xFFFFFFFFu;
#endif

    struct Message {
        bool used;
        s8 player;
        u8 lines;
        u8 measured; // bit per line: width known
        u8 evicted;  // 1 while fading out due to capacity eviction
        u8 pad;
        s16 id;
        s16 slot;        // place in the stack, 0 = newest
        s32 born;        // tracker frame (snaps to now on Pinned in-place refresh)
        s32 moved;       // tracker frame the glide to `slot` began
        s32 evictFrame;  // tracker frame capacity eviction began
        u32 seq;         // monotonic post order tie-breaker
        u32 pinSeq;      // creation order key kept stable across Pinned refreshes
        float from;      // stack place the glide started from (kEnterFrom = below)
        float evictAlpha;// alpha sampled at capacity eviction so exit never jumps up
        float width[kMaxLines];
        gfx::Rgba color[kMaxLines];
        char text[kMaxLines][kLineChars + 1];
    };

#ifdef __MWERKS__
    static Message* s_messages = NULL;
#else
    static Message s_messagesStatic[kPlayers * kPerPlayer];
    static Message* s_messages = s_messagesStatic;
#endif

    void attach()
    {
#ifdef __MWERKS__
        if (s_messages == NULL)
        {
            s_messages = static_cast<Message*>(game::allocNetworkZero(static_cast<u32>(sizeof(Message) * kPlayers * kPerPlayer)));
            if (s_messages == NULL)
            {
                TM_LOG("osd: messages alloc failed (%u B in Network)\n",
                       static_cast<unsigned>(sizeof(Message) * kPlayers * kPerPlayer));
            }
        }
#endif
        reset();
    }

    void detach()
    {
        reset();
#ifdef __MWERKS__
        game::freeNetworkSlot(reinterpret_cast<void**>(&s_messages));
#endif
    }

    void reset()
    {
        s_seq = 0;
        s_autoFadeSuppress = false;
#ifdef __MWERKS__
        s_occFrame = 0xFFFFFFFFu;
#endif
        if (s_messages == NULL)
        {
            return;
        }
        for (int i = 0; i < kPlayers * kPerPlayer; i++)
        {
            s_messages[i].used = false;
        }
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    // The stack place a message is drawn at now (between `from` and `slot`
    // while it glides). No animation while frame advance holds the game.
    static float place(const Message& m, s32 now)
    {
        if (game::frozen())
        {
            return static_cast<float>(m.slot);
        }
        float t = ui::style::easeOutCubic(static_cast<float>(now - m.moved + 1) / kGlideFrames);
        return m.from + (static_cast<float>(m.slot) - m.from) * t;
    }

    static bool expired(const Message& m, s32 now)
    {
        if (m.evicted != 0u)
        {
            return now < m.evictFrame || now - m.evictFrame >= (game::frozen() ? 0 : kExitFrames);
        }
        return now < m.born || now - m.born >= kLifetime;
    }

    // Single monotonic opacity curve for normal-lifetime cards: crisp <=2f entry,
    // calm 1.0 hold, and smooth monotonic final-20f dissolve (1.0 -> 0.0, zero jump).
    static float normalAlpha(int age, bool frozen, float from)
    {
        if (age < 0 || age >= kLifetime)
        {
            return 0.0f;
        }
        if (frozen)
        {
            return 1.0f;
        }
        if (age >= kLifetime - kFadeFrames)
        {
            float u = static_cast<float>(kLifetime - age) / static_cast<float>(kFadeFrames + 1);
            return u * (0.4f + 0.6f * u);
        }
        if (from < 0.0f && age < kEnterFrames)
        {
            return ui::style::easeOutCubic(static_cast<float>(age + 1) / static_cast<float>(kEnterFrames));
        }
        return 1.0f;
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    // Drops expired messages and assigns active messages of `player`'s stack their
    // places (stable pinSeq order in Pinned mode; chronological FIFO in Rolling mode).
    static void restack(int player, s32 now)
    {
        if (s_messages == NULL)
        {
            return;
        }
        bool frozen = game::frozen();
        bool rolling = (main::settings().osdPresets.flags & main::kOsdFlagRolling) != 0u;
        Message* order[kPerPlayer];
        int n = 0;
        for (int i = 0; i < kPlayers * kPerPlayer; i++)
        {
            Message& m = s_messages[i];
            if (!m.used || m.player != player)
            {
                continue;
            }
            if (expired(m, now))
            {
                m.used = false;
                continue;
            }
            // Already-evicted cards stay at their final slot while fading out.
            if (m.evicted != 0u || n >= kPerPlayer)
            {
                continue;
            }
            int j = n++;
            while (j > 0)
            {
                const Message* prev = order[j - 1];
                bool before = rolling
                                  ? (prev->born < m.born || (prev->born == m.born && prev->seq < m.seq))
                                  : (prev->pinSeq < m.pinSeq);
                if (!before)
                {
                    break;
                }
                order[j] = order[j - 1];
                j--;
            }
            order[j] = &m;
        }
        for (int k = 0; k < n; k++)
        {
            Message& m = *order[k];
            if (m.slot != k)
            {
                if (frozen)
                {
                    m.from = static_cast<float>(k);
                    m.moved = now - kGlideFrames;
                }
                else
                {
                    m.from = m.slot < 0 ? static_cast<float>(k) : place(m, now);
                    m.moved = now;
                }
                m.slot = static_cast<s16>(k);
            }
        }
    }

    static void fillMessageLines(Message& m, const char* buf, gfx::Rgba color)
    {
        m.measured = 0;
        m.lines = 0;
        const char* p = buf;
        while (m.lines < kMaxLines)
        {
            const char* end = p;
            while (*end != '\0' && *end != '\n')
            {
                end++;
            }
            u32 len = static_cast<u32>(end - p);
            len = len > kLineChars ? kLineChars : len;
            memcpy(m.text[m.lines], p, len);
            m.text[m.lines][len] = '\0';
            m.color[m.lines] = color;
            m.lines++;
            if (*end == '\0')
            {
                break;
            }
            p = end + 1;
        }
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    void setAutoFadeSuppress(bool suppress)
    {
        s_autoFadeSuppress = suppress;
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif

    Message* post(int player, int id, gfx::Rgba color, const char* format, ...)
    {
        if (s_messages == NULL || player < 0 || player >= kPlayers)
        {
            return NULL;
        }
        if (s_autoFadeSuppress && id != kIdAutoFade && id != kIdSavestate)
        {
            return NULL;
        }
        const main::Settings& st = main::settings();
        int replayPrimary = game::replayPrimaryPlayer();
        bool isOther = (replayPrimary >= 0) ? (player != replayPrimary) : game::cpuPlayer(player, false);
        if (st.size != 0 && isOther && (st.osdPresets.flags & main::kOsdFlagShowCpu) == 0u)
        {
            return NULL;
        }
        s32 now = game::trackerFrame();
        bool frozen = game::frozen();
        bool rolling = (st.osdPresets.flags & main::kOsdFlagRolling) != 0u;
        restack(player, now);

        char buf[kMaxLines * (kLineChars + 1)];
        va_list args;
        va_start(args, format);
        vsnprintf(buf, sizeof(buf), format, args);
        va_end(args);

        Message* inPlace = NULL;
        Message* oldest = NULL;
        Message* oldestExiting = NULL;
        Message* free = NULL;
        int count = 0;
        for (int i = 0; i < kPlayers * kPerPlayer; i++)
        {
            Message& m = s_messages[i];
            if (!m.used)
            {
                free = free == NULL ? &m : free;
                continue;
            }
            if (m.evicted != 0u)
            {
                if (oldestExiting == NULL || m.evictFrame < oldestExiting->evictFrame)
                {
                    oldestExiting = &m;
                }
                continue;
            }
            if (m.player == player)
            {
                // Pinned (default): every active tech refreshes in its exact slot
                // (zero musical-chairs swapping; bottom bar snaps back to 100%).
                // Rolling: push fresh FIFO cards per rep, coalescing live kIdCombo,
                // same-hitlag multi-hit kIdSdi, same-ledgedash Hang -> GALINT,
                // and Shield Adv "Actual:" corrections.
                bool coalesce = !rolling
                                    ? (m.id == id)
                                    : (m.id == id
                                       && rollingShouldCoalesce(id, now - m.born, m.lines > 1 ? m.text[1] : NULL, buf));
                if (coalesce && (inPlace == NULL || m.born > inPlace->born || (m.born == inPlace->born && m.seq > inPlace->seq)))
                {
                    inPlace = &m;
                }
                count++;
                oldest = oldest == NULL || m.born < oldest->born
                             || (m.born == oldest->born && m.seq < oldest->seq)
                             ? &m
                             : oldest;
            }
        }
        if (inPlace != NULL)
        {
            inPlace->born = now;
            inPlace->seq = ++s_seq;
            inPlace->from = static_cast<float>(inPlace->slot);
            inPlace->moved = now - kGlideFrames;
            fillMessageLines(*inPlace, buf, color);
            TM_LOG("osd: P%d id %d: %s%s%s%s%s\n", player + 1, id, inPlace->text[0], inPlace->lines > 1 ? " | " : "",
                   inPlace->lines > 1 ? inPlace->text[1] : "", inPlace->lines > 2 ? " | " : "",
                   inPlace->lines > 2 ? inPlace->text[2] : "");
            return inPlace;
        }
        int limit = main::settings().osd.maxMessages;
        limit = limit < 1 || limit > kPerPlayer ? kPerPlayer : limit;
        limit = maxVisibleSlots(s_position, gfx::xScale(), limit);
        Message* m = free != NULL ? free : oldestExiting;
        if (count >= limit && oldest != NULL)
        {
            if (!frozen && m != NULL)
            {
                // Smoothly evict oldest card over kExitFrames from its current alpha.
                oldest->evictAlpha = normalAlpha(now - oldest->born, false, oldest->from);
                oldest->evicted = 1u;
                oldest->evictFrame = now;
            }
            else
            {
                m = oldest;
            }
        }
        if (m == NULL)
        {
            return NULL;
        }

        m->used = true;
        m->player = static_cast<s8>(player);
        m->evicted = 0u;
        m->pad = 0u;
        m->id = static_cast<s16>(id);
        m->born = now;
        m->evictFrame = 0;
        m->evictAlpha = 1.0f;
        m->seq = ++s_seq;
        m->pinSeq = m->seq;
        fillMessageLines(*m, buf, color);
        m->slot = -1;
        restack(player, now);
        if (frozen)
        {
            m->from = static_cast<float>(m->slot);
            m->moved = now - kGlideFrames;
        }
        else
        {
            m->from = kEnterFrom;
            m->moved = now;
        }

        TM_LOG("osd: P%d id %d: %s%s%s%s%s\n", player + 1, id, m->text[0], m->lines > 1 ? " | " : "",
               m->lines > 1 ? m->text[1] : "", m->lines > 2 ? " | " : "", m->lines > 2 ? m->text[2] : "");
        return m;
    }

    void lineColor(Message* m, int line, gfx::Rgba color)
    {
        if (m != NULL && line >= 0 && line < m->lines)
        {
            m->color[line] = color;
        }
    }

    void setPosition(int position)
    {
        s_position = position >= 0 && position < kPositionCount ? position : kPositionHud;
    }

    bool visible()
    {
        if (s_messages == NULL)
        {
            return false;
        }
        s32 now = game::trackerFrame();
        for (int i = 0; i < kPlayers * kPerPlayer; i++)
        {
            const Message& m = s_messages[i];
            if (m.used && !expired(m, now))
            {
                return true;
            }
        }
        return false;
    }

    static gfx::Rgba fadeA(gfx::Rgba c, u32 a256)
    {
        return a256 >= 256u ? c : ((c & 0xFFFFFF00u) | (((c & 0xFFu) * a256) >> 8));
    }

#ifdef __MWERKS__
#pragma dont_inline on
#endif
    static void drawMessage(Message& m, s32 now, float scale, float floorY, float topY, int playerCount,
                            const ThemeColors& t, bool& hasPrevBot, float& prevBot)
    {
        bool frozen = game::frozen();
        int age = now - m.born;
        float alpha = 1.0f;
        float exitSlide = 0.0f;
        if (m.evicted != 0u)
        {
            float u = 1.0f - static_cast<float>(now - m.evictFrame + 1) / static_cast<float>(kExitFrames + 1);
            if (u <= 0.0f)
            {
                return;
            }
            alpha = m.evictAlpha * u * u;
            exitSlide = (1.0f - u * u) * 6.0f;
        }
        else
        {
            alpha = normalAlpha(age, frozen, m.from);
            if (alpha <= 0.0f)
            {
                return;
            }
        }

        float xs = gfx::xScale();
        float ws = widthScale(xs);
        float w = kBoxWidth * ws;
        float h = kBoxHeight;
        StackPlace at = stackPlace(s_position, m.player, xs, floorY, topY, playerCount);
        float slot = place(m, now);
        float cx = at.x + slot * at.dx;
        float cy = at.y + slot * at.dy;
        if (exitSlide > 0.0f)
        {
            if (at.dy < 0.0f) cy -= exitSlide;
            else if (at.dx != 0.0f) cx += at.dx > 0.0f ? exitSlide : -exitSlide;
        }
        // Keep horizontal TopLeft/TopRight cards strictly inside the 5% CRT safe span.
        if (at.dx != 0.0f)
        {
            float minCx = ui::layout::kSafeMarginX + w * 0.5f;
            float maxCx = 640.0f - ui::layout::kSafeMarginX - w * 0.5f;
            if (cx < minCx) cx = minCx;
            else if (cx > maxCx) cx = maxCx;
        }
        bool atRest = frozen || (now - m.moved + 1 >= kGlideFrames && m.evicted == 0u);
        float left = cx - w * 0.5f;
        float top = cy - h * 0.5f;
        if (atRest)
        {
            left = ui::style::snapPx(left);
            top = ui::style::snapPx(top);
            cx = left + w * 0.5f;
        }
        float bottom = top + h;
        alpha *= fighterOcclusionAlpha(left, top, left + w, bottom);
        u32 a256 = alpha >= 0.999f ? 256u : static_cast<u32>(alpha * 256.0f);
        // Prevent overlap while an older card glides up above an entering card:
        // keep bottom anchored and reveal the entering card cleanly below prevBot.
        if (at.dy < 0.0f && m.evicted == 0u)
        {
            float minTop = prevBot + ((-at.dy) - kBoxHeight);
            if (hasPrevBot && top < minTop && m.from < static_cast<float>(m.slot))
            {
                top = minTop;
                h = bottom - top;
                if (h <= kStrip + 2.0f)
                {
                    return;
                }
            }
            if (!hasPrevBot || bottom > prevBot)
            {
                prevBot = bottom;
                hasPrevBot = true;
            }
        }
        if (t.bodyColor != 0)
        {
            gfx::fillRect(left, top, w, h, fadeA(t.bodyColor, a256));
        }
        u8 cbMode = ui::activeColorblindMode();
        // Clean 3px bottom time-to-disappear bar (snaps to 100% on refresh; strictly zero side strips).
        if (h > kStrip + 1.0f)
        {
            float barY = bottom - kStrip;
            if (t.trackColor != 0)
            {
                gfx::fillRect(left, barY, w, kStrip, fadeA(t.trackColor, a256));
            }
            if (m.evicted == 0u && age < kLifetime)
            {
                float remFrac = static_cast<float>(kLifetime - age) / static_cast<float>(kLifetime);
                float fillW = w * remFrac;
                if (fillW > 0.5f)
                {
                    gfx::Rgba barCol = ui::remapGradeColor(m.color[0], cbMode);
                    gfx::fillRect(left, barY, fillW, kStrip, fadeA(barCol, a256));
                }
            }
        }
        gfx::Rgba shadowCol = fadeA(kShadow, a256);
        // Centre the lines' capital-height block vertically inside the card body above the 3px bar.
        float bodyH = h - kStrip;
        float block = (m.lines - 1) * kLinePitch + kTextCap;
        float capTop = top + (bodyH - block) * 0.5f;
        float y = ui::style::textYForCap(capTop, scale);
        for (int i = 0; i < m.lines; i++)
        {
            float lineCapTop = capTop + i * kLinePitch;
            if (h < kBoxHeight - 0.5f && (lineCapTop < top + 1.0f || lineCapTop + kTextCap > bottom - kStrip - 1.0f))
            {
                y += kLinePitch;
                continue;
            }
            if (!(m.measured & (1 << i)))
            {
                m.width[i] = gfx::textWidth(m.text[i], scale);
                m.measured |= 1 << i;
            }
            float sx = scale;
            float tw = m.width[i];
            if (tw > kTextWidth * ws)
            {
                sx = scale * kTextWidth * ws / tw;
                tw = kTextWidth * ws;
            }
            float tx = cx - tw * 0.5f;
            float ty = y;
            if (atRest)
            {
                tx = ui::style::snapPx(tx);
                ty = ui::style::snapPx(ty);
            }
            gfx::textShadow(tx, ty, m.text[i], fadeA(ui::remapGradeColor(m.color[i], cbMode), a256), shadowCol,
                            sx, scale, xs, 1.0f);
            y += kLinePitch;
        }
    }
#ifdef __MWERKS__
#pragma dont_inline reset
#endif

    void draw()
    {
        if (s_messages == NULL)
        {
            return;
        }
        float unit = gfx::lineHeight(1.0f);
        if (unit <= 0.0f)
        {
            return;
        }
        float scale = ui::style::scaleForCap(kTextCap);
        const main::Settings& s = main::settings();
        ThemeColors theme;
        resolveThemeTo(s.size ? s.osd.bgColor : static_cast<u8>(main::kDefaultOsdBgColor),
                       s.size ? s.osd.bgAlpha : static_cast<u8>(main::kDefaultOsdAlpha), theme);
        bool recBar = record::barVisible();
        float floorY = recBar ? ui::layout::recBarOsdFloor() : 0.0f;
        if (!game::trainingGameMode())
        {
            // Stock Versus renders stock icons at y ~ 384..397 above portraits;
            // cap bottom OSDs at 374 so even frame-0 glide-in (+4.9 px) stays clear.
            if (floorY <= 0.0f || floorY > 374.0f)
            {
                floorY = 374.0f;
            }
        }
        float topY = 0.0f;
        if (s_position == kPositionTopLeft || s_position == kPositionTopRight)
        {
            topY = main::extraOsdTopStartY(s_position == kPositionTopRight);
            if (topY <= 0.0f)
            {
                using namespace ui::layout;
                Box band = topBand();
                topY = (!empty(band) && band.y1 + kStepGap > kSafeMarginY) ? (band.y1 + kStepGap) : kSafeMarginY;
            }
        }
        int playerCount = 2;
        for (int i = 0; i < game::kMaxTracked; i++)
        {
            const game::Tracked* tr = game::tracked(i);
            if (tr != NULL && tr->playerNo >= 2)
            {
                playerCount = 4;
                break;
            }
        }
        for (int i = 0; i < kPlayers * kPerPlayer && playerCount <= 2; i++)
        {
            if (s_messages[i].used && s_messages[i].player >= 2)
            {
                playerCount = 4;
            }
        }
        s32 now = game::trackerFrame();
        for (int p = 0; p < kPlayers; p++)
        {
            restack(p, now);
            bool hasPrevBot = false;
            float prevBot = 0.0f;
            // Oldest first, so newer boxes cover older ones while they glide.
            for (int slot = kPerPlayer - 1; slot >= 0; slot--)
            {
                for (int i = 0; i < kPlayers * kPerPlayer; i++)
                {
                    Message& m = s_messages[i];
                    if (m.used && m.player == p && m.slot == slot)
                    {
                        drawMessage(m, now, scale, floorY, topY, playerCount, theme, hasPrevBot, prevBot);
                    }
                }
            }
        }
    }

#ifdef TM_MODULE_MAIN
#pragma force_active on
#endif
    float fighterOcclusionAlpha(float x0, float y0, float x1, float y1)
    {
        if ((main::settings().osdPresets.flags & main::kOsdFlagFadeOverFighters) == 0u)
        {
            return 1.0f;
        }
#ifdef __MWERKS__
        static int s_occCount = 0;
        static float s_occX[game::kMaxFighters];
        static float s_occY[game::kMaxFighters];
        u32 frame = game::frameCounter();
        if (frame != s_occFrame)
        {
            s_occFrame = frame;
            s_occCount = 0;
            gfCameraManager* camMgr = gfCameraManager::getManager();
            if (game::isRam(camMgr))
            {
                game::FighterRef refs[game::kMaxFighters];
                int n = game::listFighters(refs, game::kMaxFighters);
                for (int i = 0; i < n && s_occCount < game::kMaxFighters; i++)
                {
                    game::FighterState st;
                    if (!game::readState(refs[i], st))
                    {
                        continue;
                    }
                    Vec3f wp(st.x, st.y + 8.0f, 0.0f);
                    Vec2f sp(0.0f, 0.0f);
                    camMgr->m_cameras[0].calcProjection3Dto2D(&wp, &sp);
                    if (sp.m_x >= -64.0f && sp.m_x <= 704.0f && sp.m_y >= -64.0f && sp.m_y <= 544.0f)
                    {
                        s_occX[s_occCount] = sp.m_x;
                        s_occY[s_occCount] = sp.m_y;
                        s_occCount++;
                    }
                }
            }
        }
        return ui::layout::fighterOcclusionScale(true, x0, y0, x1, y1, s_occX, s_occY, s_occCount,
                                                 36.0f * gfx::xScale(), 36.0f);
#else
        (void)x0;
        (void)y0;
        (void)x1;
        (void)y1;
        return 1.0f;
#endif
    }
#ifdef TM_MODULE_MAIN
#pragma force_active reset
#endif
}
}
