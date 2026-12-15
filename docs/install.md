# Installing Project+ Training Mode Mod (P+TMM)

P+TMM ships either as a ready-to-run Dolphin / packed `sd.raw` package or as a single plugin file (`TrainingMode.rel`) that drops into an existing **Project+ v3.2.1** build. No other Project+ files are modified, and removing `TrainingMode.rel` uninstalls the mod cleanly.

Before installing:

- **Offline play only:** Do not install P+TMM into a netplay build.
- **ProjectPunch compatibility:** Project+ does not have enough memory to load P+TMM alongside [ProjectPunch](https://github.com/WispSSBM/ProjectPunch). Remove `ProjectPunch.rel` from `Project+/pf/plugins/` before adding `TrainingMode.rel`. P+TMM builds on Wisp's MIT-licensed ProjectPunch work (with Wisp's blessing) and includes its core training tools (frame advance, ledgedash/GALINT HUD, color overlays, invisible techs, and frame advantage).
- **Back up your SD card:** Keep a spare copy of your `sd.raw` (Dolphin) or SD card folder (Wii) before editing.

---

## Option 1: On Brawl Online (`v0.2.47+`, Games / Add Mod Folder)

Brawl Online enables SD card writes by default and isolates the Wii NAND save store per custom game, so your normal Project+ netplay card and save stay untouched.

### Add mod folder (pre-packed archive - recommended)

1. Download `TrainingMode-<version>-Dolphin-sd.zip` from [GitHub Releases](https://github.com/skierrz/pplus-training-mode/releases) and extract it to a permanent folder outside Downloads. The folder includes `sd.raw` and `Launcher/Project+ Offline Launcher.dol`.
2. Open Brawl Online, select the **Games** tab in the left sidebar, and click **Add mod folder** in the right sidebar.
3. Choose the extracted folder and click **Add**. Brawl Online automatically detects `Launcher/Project+ Offline Launcher.dol`, `sd.raw`, and your Brawl disc from Settings.
4. Launch offline by **right-clicking** the entry in **Games** (or on a Home game chip) and clicking **Play offline**, or choose it from the arrow on the **Launch** button on the **Play** page. Custom added games launch offline automatically; do not click **Create room**.

### Manual setup (`Add game` with your own patched `sd.raw`)

1. Follow the Dolphin steps under Option 4 below on a separate copy of your Project+ v3.2.1 `sd.raw` and store it in a permanent folder outside Downloads. Never modify Brawl Online's regular Project+ netplay SD card.
2. In Brawl Online, open the **Games** tab and click **Add game**.
3. Click **Use my Brawl disc** under **Disc image**, set **SD card image** to your patched `sd.raw`, and set **Mod launcher** to `Project+ Offline Launcher.dol`.
   - **Important:** Do **not** leave **Mod launcher** blank and do **not** pick `Project+ Netplay Launcher.dol`. Leaving it blank causes Brawl Online to lock onto `/Project+/NETPLAY.GCT`, where P+TMM stays disabled.
   - Brawl Online already stores `Project+ Offline Launcher.dol` at:
     - **Windows:** `%APPDATA%\Brawl Online\netplay\User\Launcher\Project+ Offline Launcher.dol`
     - **macOS:** `~/Library/Application Support/Brawl Online/netplay/User/Launcher/Project+ Offline Launcher.dol`
     - **Linux:** `~/.config/Brawl Online/netplay/User/Launcher/Project+ Offline Launcher.dol`
     - *(Or `<Game Files folder>/User/Launcher/Project+ Offline Launcher.dol` if you moved Game Files in Brawl Online Settings.)*
4. Click **Add**, then launch via right-click -> **Play offline** (or the **Launch** dropdown on **Play**). Do not click **Create room**.

---

## Option 2: On Brawlback (One-Step Game Config)

Do not replace your **Fresh Project+ SD card** under Brawlback **Settings -> Game Files**; importing a separate game config leaves your regular Project+ rollback setup untouched.

### One-step import (pre-packed zip)

1. Download the pre-packed Dolphin SD archive (`TrainingMode-<version>-Dolphin-sd.zip`) from [GitHub Releases](https://github.com/skierrz/pplus-training-mode/releases) (it includes an embedded `game.json` alongside `sd.raw`).
2. Open Brawlback **Settings -> Configs** and drag and drop the `.zip` directly onto the window without extracting it (or click **Browse** and select the `.zip`).
3. Wait for Brawlback to finish importing **P+ Training Mode Mod (P+TMM)**.
4. On the **Play** screen, switch to the **Offline** tab, select **P+ Training Mode Mod (P+TMM)**, and click **Play offline**. Switch back to **Project+** on the **Netplay** tab for rollback netplay.

### Using your own patched `sd.raw`

1. Follow the Dolphin steps under Option 4 below on a separate copy of your Project+ v3.2.1 `sd.raw` and store it in a permanent folder outside Downloads.
2. In Brawlback, open **Settings -> Configs** and drag and drop `TrainingMode-Brawlback-config.json` (included inside `TrainingMode-<version>-SD-card-files.zip`) onto the window.
3. When Brawlback prompts for the SD card image, pick your patched `sd.raw`.
4. Launch **P+ Training Mode Mod (P+TMM)** from the **Play -> Offline** tab.

---

## Option 3: Pre-Packed SD Card Image (Standalone Project+ Dolphin)

1. Download the pre-packed Dolphin SD archive (`TrainingMode-<version>-Dolphin-sd.zip`) from [GitHub Releases](https://github.com/skierrz/pplus-training-mode/releases) or the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ).
2. Extract `sd.raw` to a separate local folder.
3. In Dolphin (**Config -> Wii -> SD Card Settings**), point **SD Card Path** at that `sd.raw`, enable **Insert SD Card** and **Allow Writes to SD Card**, and uncheck **Automatically Sync with Folder**.
4. Launch **Project+ Offline Launcher** with your Super Smash Bros. Brawl (USA, `RSBE01` rev 2) disc image.

---

## Option 4: Add `TrainingMode.rel` to an Existing Project+ v3.2.1 Build

Download `TrainingMode.rel` from [GitHub Releases](https://github.com/skierrz/pplus-training-mode/releases).

### On Dolphin (`sd.raw`)

Project+ on Dolphin stores its virtual SD card in `sd.raw`. Use Dolphin's built-in SD Card Sync controls to add the plugin:

1. **Stop the game** if Project+ is running (Dolphin itself can stay open).
2. Open **Options -> Configuration -> Wii**, and locate **SD Card Settings**.
3. Enable both **Insert SD Card** and **Allow Writes to SD Card**. Without writes enabled, P+TMM cannot save settings or `.tmr` recordings and will display `"Lab settings not saved: the SD card is locked"` in matches.
4. Check **SD Sync Folder**. Unpacking replaces everything inside that folder, so choose an empty directory (for example, a new `sd` folder next to `sd.raw`) if it is unset or holds other files.
5. Click **Unpack SD Card Now** and confirm. Your SD Sync Folder now contains the `Project+` directory.
6. Copy `TrainingMode.rel` into `Project+/pf/plugins/` inside that folder, replacing any older copy.
7. Return to **SD Card Settings**, click **Pack SD Card Now**, and confirm.
8. Launch Project+ as usual.

> **Tip:** If **Automatically Sync with Folder** is enabled, Dolphin packs the folder into `sd.raw` on launch and unpacks it back on exit (when **Allow Writes to SD Card** is checked). In that mode you can skip steps 5 and 7 and copy `TrainingMode.rel` straight into your SD Sync Folder's `Project+/pf/plugins/` while the game is stopped.

### On a Wii

Dolphin is the primary test target; strict Wii-compatibility suites covering MMU, accurate CPU cache, DSP LLE, and heap checks pass in Dolphin, though physical Wii hardware is not thoroughly tested yet. Console reports are welcome on Discord or GitHub Issues.

1. Power off the Wii and insert its SD card into your computer.
2. Open `Project+/pf/plugins/` on the SD card.
3. Copy `TrainingMode.rel` into that folder (replacing any older copy and removing `ProjectPunch.rel` if present).
4. Reinsert the SD card into the Wii and launch Project+ as usual.

---

## Verifying the Installation

1. Launch Project+. P+TMM boots directly to Training's character select with the 3-tab **Boot Menu** open (`All Modes`, `Scenarios`, `Tech & Arcade`; hold `X` or `Y` on GameCube/Classic, or `-` on Nunchuk/Wii Remote, during boot to go to Versus instead).
2. Choose **Training Lab** (or any Scenario or Tech & Arcade mode), pick fighters and a stage, and start the match.
3. Confirm the **`P+TM`** version watermark appears cleanly in the bottom-right corner.
4. Press **Start** (`+` on Wii controllers) to open or close the in-match **Lab Menu**. Select **Brawl Training** near the bottom of the Lab Menu's left sidebar (or inside the **Lab** tab in Top Tabs mode) to switch to Brawl's built-in Training pause menu, and press **B** or close Brawl's menu to return to the match.
5. Project+'s in-match Code Menu shortcut (`L + R + D-Pad Down`) is disabled by default in Training to prevent conflicts. Re-enable it under **Controls > Allow P+ Code Menu**. Main Menu access (**Versus > Codes**) and regular Versus matches are unchanged.

### Troubleshooting

- **Boot Menu does not appear:** Confirm the file is named `TrainingMode.rel` directly inside `Project+/pf/plugins/` (not nested in a subfolder). On Dolphin, confirm you clicked **Pack SD Card Now** (or enabled **Automatically Sync with Folder**).
- **Settings do not save:** Confirm **Allow Writes to SD Card** is enabled in Dolphin's **Wii -> SD Card Settings** (or check the physical write-lock switch on a Wii SD card). P+TMM writes its settings, bests, and `.tmr` recordings strictly inside `/Project+/tm/`.

---

## Watching and Taking Over SD Replays (`.bin` and `.brep`)

P+TMM enhances Brawl's native **Vault -> Replays** browser so you can watch and take control of replays stored directly on your SD card alongside stock Wii Vault replays:

1. Copy your Project+ / Brawlback `.bin` replay files (including `YYYY-MM/` date subfolders) or same-build Brawl Online `.brep` replay files into `/Project+/replays/` on your SD card (or unpack `sd.raw`, copy them into `Project+/replays/`, and pack `sd.raw` back).
2. Open **Replays** right below **Training Lab** on the Boot Menu's **All Modes** tab (or navigate to Brawl's **Vault -> Replays**), verify **Takeover: On** in the Vault footer, and launch any replay.
3. During playback:
   - Press **Start** (`+`) to open the 3-tab Replay Pause Menu (**Playback**, **Visuals**, **OSDs**) and toggle takeover or choose which port (`P1`-`P4`) to control.
   - In **Watch** mode: press **Z** to pause/resume playback, **R** to step `+1f` while paused (or hold **R** for `4x` fast-forward while playing), **X** / **Y** to jump between stock markers, **B** to hide/show the HUD, or press your takeover trigger to take control live.
   - In **Live Takeover**: press **D-Pad Left** (or **Start -> Z**) for an instant retry from the takeover point, **Start** for the Replay Pause Menu (**Return to Watch** is Row 1), or export the moment as a `.tmr` training setup.

*Note on `.brep` builds:* Same-build cross-client `.brep` replays play cleanly across Dolphin and Wii. Replays recorded on a different Project+ build are rejected up front with `"Different P+ version."`

---

## Uninstalling

Delete `TrainingMode.rel` from `Project+/pf/plugins/` (and optionally `/Project+/tm/` if you do not want to keep saved settings, best streaks, or exported recordings).

---

## Getting Help and Reporting Bugs

Ask in the [P+TMM Discord](https://discord.gg/WHNtJd2KAJ) or open a [GitHub Issue](https://github.com/skierrz/pplus-training-mode/issues) with:

- Whether you are on Brawl Online, Brawlback, Dolphin, or a Wii, and which Project+ v3.2.1 download you are using.
- Fighter, stage, settings, and exact steps to reproduce.
- On Dolphin, the end of **View -> Show Log** if the game froze or crashed.

See [limitations.md](limitations.md) for known limitations.
