"""LZO1X decompression, in pure Python.

Written from the description of the LZO1X stream format in the Linux
kernel's Documentation/staging/lzo.rst ("LZO stream format as understood
by Linux's LZO decompressor"), not from any LZO source code. The original
LZO library is GPL and is not used. lzo1x-1 and lzo1x-999 differ only in
how they search for matches; both write this one stream format.

The stream is a series of instructions. A "state" (0..4) remembers how
many literals the previous instruction copied, which changes what the
next 0000xxxx instruction means:

  first byte only:
    0..16    an ordinary instruction (state 0)
    17       reserved (the kernel's bitstream-version marker); rejected
    18..255  copy (byte - 17) literals; state = that count, at most 4

  0000LLLL, state 0       long literal run: 3 + (L or 15 + ext) literals,
                          state 4
  0000DDSS HHHHHHHH, state 1..3
                          2-byte match, distance (H << 2) + D + 1
  0000DDSS HHHHHHHH, state 4
                          3-byte match, distance (H << 2) + D + 2049
  0001HLLL DDDDDDSS DDDDDDDD
                          match of 2 + (L or 7 + ext) bytes, distance
                          16384 + (H << 14) + D (D the 14 bits of the
                          little-endian u16 >> 2); distance 16384 exactly
                          (H = 0, D = 0) ends the stream
  001LLLLL DDDDDDSS DDDDDDDD
                          match of 2 + (L or 31 + ext) bytes, distance D + 1
  01LDDDSS HHHHHHHH       match of 3 + L bytes, distance (H << 3) + D + 1
  1LLDDDSS HHHHHHHH       match of 5 + L bytes, distance (H << 3) + D + 1

"ext" is a run of zero bytes, 255 each, ended by a non-zero byte added as
is. After every match, SS literals (0..3) follow it and state = SS.
Matches may overlap their own output (distance < length).
"""

__all__ = ["lzo1x_decompress"]


def lzo1x_decompress(src, out_len):
    """Decompress one LZO1X stream from src; out_len is the most it may
    produce. Returns the bytes up to the end-of-stream marker.

    Raises ValueError, naming the input offset, if the input ends before
    the marker, the output would pass out_len, or a match reaches back
    before the start of the output."""
    src = bytes(src)
    n = len(src)
    out = bytearray()
    ip = 0

    def need(k, what):
        if ip + k > n:
            raise ValueError("LZO1X input truncated at offset %d (%s needs %d bytes, %d left)"
                             % (ip, what, k, n - ip))

    def ext(base, what):
        # A length's extension: zero bytes count 255 each, a non-zero ends it.
        nonlocal ip
        add = 0
        while True:
            need(1, what)
            b = src[ip]
            ip += 1
            if b:
                return base + add + b
            add += 255

    def literals(count, at):
        nonlocal ip
        need(count, "literal run")
        if len(out) + count > out_len:
            raise ValueError("LZO1X output overrun at input offset %d (%d literals, %d of %d bytes written)"
                             % (at, count, len(out), out_len))
        out.extend(src[ip:ip + count])
        ip += count

    def match(dist, length, at):
        start = len(out) - dist
        if start < 0:
            raise ValueError("LZO1X match before the output's start at input offset %d (distance %d, %d bytes written)"
                             % (at, dist, len(out)))
        if len(out) + length > out_len:
            raise ValueError("LZO1X output overrun at input offset %d (match of %d, %d of %d bytes written)"
                             % (at, length, len(out), out_len))
        if dist >= length:
            out.extend(out[start:start + length])
        else:
            # Overlapping: the copy repeats the last `dist` bytes.
            chunk = out[start:]
            reps, rest = divmod(length, dist)
            out.extend(chunk * reps + chunk[:rest])

    state = 0
    need(1, "first byte")
    if src[0] == 17:
        raise ValueError("LZO1X first byte 17 (a bitstream-version marker) at offset 0 is not LZO1X")
    if src[0] > 17:
        ip = 1
        count = src[0] - 17
        literals(count, 0)
        state = count if count < 4 else 4

    while True:
        at = ip
        need(1, "instruction")
        t = src[ip]
        ip += 1
        if t < 16:
            if state == 0:
                count = ext(3 + 15, "literal length") if t == 0 else 3 + t
                literals(count, at)
                state = 4
                continue
            need(1, "match distance")
            h = src[ip]
            ip += 1
            if state < 4:
                match((h << 2) + (t >> 2) + 1, 2, at)
            else:
                match((h << 2) + (t >> 2) + 2049, 3, at)
            s = t & 3
        elif t < 32:
            length = ext(2 + 7, "match length") if (t & 7) == 0 else 2 + (t & 7)
            need(2, "match distance")
            v = src[ip] | (src[ip + 1] << 8)
            ip += 2
            dist = 16384 + ((t & 8) << 11) + (v >> 2)
            if dist == 16384:
                if length != 3:
                    raise ValueError("LZO1X bad end-of-stream marker at offset %d" % at)
                return bytes(out)
            match(dist, length, at)
            s = v & 3
        elif t < 64:
            length = ext(2 + 31, "match length") if (t & 31) == 0 else 2 + (t & 31)
            need(2, "match distance")
            v = src[ip] | (src[ip + 1] << 8)
            ip += 2
            match((v >> 2) + 1, length, at)
            s = v & 3
        else:
            need(1, "match distance")
            h = src[ip]
            ip += 1
            match((h << 3) + ((t >> 2) & 7) + 1, (t >> 5) + 1, at)
            s = t & 3
        if s:
            literals(s, ip)
        state = s
