"""Shared Canonical Huffman + LZSS codec and C array formatting for table generators.

Used by:
  - scripts/gen_menu_descriptions.py
  - scripts/gen_page_strings.py
  - scripts/gen_psa_opcodes.py
  - scripts/gen_status_names.py
  - tests/host/text_rules.py
"""
from collections import defaultdict
import heapq
import sys


def _dist_slot(dist):
    if dist <= 4:
        return dist - 1, 0, 0
    v = dist - 1
    extra = v.bit_length() - 2
    slot = (extra + 1) * 2 + ((v >> extra) & 1)
    base = ((2 + (slot & 1)) << extra) + 1
    return slot, dist - base, extra


def _huff_lengths(freqs, n_syms, max_bits=15):
    lens = [0] * n_syms
    active = [(w, (s,)) for s, w in enumerate(freqs) if w > 0]
    if not active:
        return lens
    if len(active) == 1:
        lens[active[0][1][0]] = 1
        return lens
    heapq.heapify(active)
    while len(active) > 1:
        w1, s1 = heapq.heappop(active)
        w2, s2 = heapq.heappop(active)
        for s in s1 + s2:
            lens[s] += 1
        heapq.heappush(active, (w1 + w2, s1 + s2))
    # Cap any depth > max_bits while preserving Kraft sum <= 1.
    while max(lens) > max_bits:
        for i in range(n_syms):
            if lens[i] > max_bits:
                lens[i] = max_bits
        kraft = sum((1 << (max_bits - l)) for l in lens if l > 0)
        limit = 1 << max_bits
        while kraft > limit:
            # Lengthen the longest non-max code (lowest weight first).
            cands = [(freqs[i], -lens[i], i) for i in range(n_syms) if 0 < lens[i] < max_bits]
            cands.sort()
            _, _, idx = cands[0]
            kraft -= 1 << (max_bits - lens[idx] - 1)
            lens[idx] += 1
    return lens


def _canonical_codes(lens):
    codes = {}
    code = 0
    for bits in range(1, 16):
        for s, l in enumerate(lens):
            if l == bits:
                codes[s] = (code, bits)
                code += 1
        code <<= 1
    return codes


def encode_huff_lzss(raw):
    for b in raw:
        if b >= 0x80:
            raise ValueError(f"Non-ASCII byte {b:#x} in Huffman+LZSS input")
    n = len(raw)
    trigrams = defaultdict(list)
    matches = [[] for _ in range(n)]
    for i in range(n - 2):
        tg = raw[i:i + 3]
        lst = trigrams[tg]
        best = {}
        limit = min(34, n - i)
        for p in reversed(lst):
            dist = i - p
            if dist > 32768:
                break
            l = 3
            while l < limit and raw[p + l] == raw[i + l]:
                l += 1
            for ll in range(3, l + 1):
                if ll not in best:
                    best[ll] = dist
            if l == limit:
                break
        if best:
            matches[i] = sorted(best.items())
        lst.append(i)

    # Iterative optimal DP parsing under exact canonical Huffman bit costs.
    ll_cost = [7] * 128 + [6] * 32
    d_cost = [5] * 30
    tokens = []
    for _pass in range(3):
        dp = [10**9] * (n + 1)
        choice = [None] * n
        dp[n] = 0
        for i in range(n - 1, -1, -1):
            c_lit = ll_cost[raw[i]] + dp[i + 1]
            dp[i] = c_lit
            choice[i] = (0, raw[i], 0)
            for ll, dist in matches[i]:
                sl, _, eb = _dist_slot(dist)
                c_m = ll_cost[125 + ll] + d_cost[sl] + eb + dp[i + ll]
                if c_m < dp[i]:
                    dp[i] = c_m
                    choice[i] = (1, ll, dist)
        tokens = []
        ll_freq = [0] * 160
        d_freq = [0] * 30
        i = 0
        while i < n:
            kind, a, b = choice[i]
            if kind == 0:
                tokens.append((0, a, 0))
                ll_freq[a] += 1
                i += 1
            else:
                tokens.append((1, a, b))
                ll_freq[125 + a] += 1
                sl, _, _ = _dist_slot(b)
                d_freq[sl] += 1
                i += a
        ll_lens = _huff_lengths(ll_freq, 160)
        d_lens = _huff_lengths(d_freq, 30)
        ll_cost = [l if l > 0 else 15 for l in ll_lens]
        d_cost = [l if l > 0 else 15 for l in d_lens]

    ll_codes = _canonical_codes(ll_lens)
    d_codes = _canonical_codes(d_lens)

    out = bytearray()
    for i in range(0, 160, 2):
        out.append((ll_lens[i] << 4) | ll_lens[i + 1])
    for i in range(0, 30, 2):
        out.append((d_lens[i] << 4) | d_lens[i + 1])

    acc = 0
    nbits = 0

    def put_bits(val, bits):
        nonlocal acc, nbits
        for k in range(bits - 1, -1, -1):
            acc = (acc << 1) | ((val >> k) & 1)
            nbits += 1
            if nbits == 8:
                out.append(acc)
                acc = 0
                nbits = 0

    for kind, a, b in tokens:
        if kind == 0:
            code, bits = ll_codes[a]
            put_bits(code, bits)
        else:
            code, bits = ll_codes[125 + a]
            put_bits(code, bits)
            sl, ex, eb = _dist_slot(b)
            dc, db = d_codes[sl]
            put_bits(dc, db)
            if eb:
                put_bits(ex, eb)
    if nbits:
        out.append(acc << (8 - nbits))
    return bytes(out)


def decode_huff_lzss(comp, raw_len):
    def build(nibbles, n_syms):
        lens = []
        for b in nibbles:
            lens.append(b >> 4)
            lens.append(b & 0xF)
        count = [0] * 16
        for l in lens[:n_syms]:
            if l:
                count[l] += 1
        first_code = [0] * 16
        first_sym = [0] * 16
        code = 0
        sym_off = 0
        for b in range(1, 16):
            first_code[b] = code
            first_sym[b] = sym_off
            code = (code + count[b]) << 1
            sym_off += count[b]
        syms = [0] * sym_off
        offs = list(first_sym)
        for s, l in enumerate(lens[:n_syms]):
            if l:
                syms[offs[l]] = s
                offs[l] += 1
        return count, first_code, first_sym, syms

    ll_tab = build(comp[0:80], 160)
    d_tab = build(comp[80:95], 30)
    bit_pos = [95 * 8]

    def read_bit():
        p = bit_pos[0]
        bit_pos[0] = p + 1
        return (comp[p >> 3] >> (7 - (p & 7))) & 1

    def dec(tab):
        count, first_code, first_sym, syms = tab
        code = 0
        for b in range(1, 16):
            code = (code << 1) | read_bit()
            d = code - first_code[b]
            if d < count[b]:
                return syms[first_sym[b] + d]
        raise AssertionError("Bad Huffman code")

    out = bytearray()
    while len(out) < raw_len:
        sym = dec(ll_tab)
        if sym < 128:
            out.append(sym)
        else:
            ln = sym - 125
            sl = dec(d_tab)
            if sl < 4:
                dist = sl + 1
            else:
                eb = (sl - 2) >> 1
                ex = 0
                for _ in range(eb):
                    ex = (ex << 1) | read_bit()
                dist = ((2 + (sl & 1)) << eb) + 1 + ex
            for _ in range(ln):
                out.append(out[-dist])
    return bytes(out)


def format_u8_array(values, indent="        ", per_line=16):
    rows = []
    for i in range(0, len(values), per_line):
        chunk = values[i:i + per_line]
        rows.append(indent + ", ".join(f"0x{v:02X}" for v in chunk) + ",")
    if rows:
        rows[-1] = rows[-1].rstrip(",")
    return "\n".join(rows)


def check_or_write(files, check, script_rel, ok_msg, wrote_msg=None, encoding="ascii"):
    """Verify (--check) or write one or more generated files with LF endings.

    files: sequence of (pathlib.Path, str) pairs.
    """
    if check:
        for path, expected in files:
            if not path.exists():
                sys.stderr.write(f"error: {path} is missing; run {script_rel}\n")
                return 1
            current = path.read_bytes().decode(encoding)
            if current != expected:
                sys.stderr.write(f"error: {path} is out of date; run {script_rel}\n")
                return 1
        print(ok_msg)
        return 0
    changed = False
    for path, content in files:
        path.parent.mkdir(parents=True, exist_ok=True)
        encoded = content.encode(encoding)
        if not path.exists() or path.read_bytes() != encoded:
            path.write_bytes(encoded)
            changed = True
    if changed:
        if wrote_msg is not None:
            print(wrote_msg)
    elif ok_msg is not None:
        print(ok_msg)
    return 0
