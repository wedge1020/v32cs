#!/usr/bin/env python3
"""mkcart.py IN.vbin OUT.v32 [TEXTURE ...] [SOUND ...] -- wraps a VBIN in a V32 cartridge,
enough for v32sim to run the tests. Each TEXTURE is a .png (8 bits per channel, not
interlaced) or a .vtex, each SOUND a .wav (16-bit PCM, 44100 Hz, mono or stereo) or a .vsnd,
each kind in the order the program numbers them (TEXTURE("...") and SOUNDFILE("...") in
order of first use). Real cartridges are made with png2vircon, wav2vircon and packrom.

mkcart.py --blank-card OUT.memc -- writes an empty memory card for v32sim -M."""
import struct, sys, wave, zlib

def png_rgba(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit("mkcart.py: %s is not a PNG" % path)
    pos, idat, plte, trns = 8, b"", None, None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            plte = body
        elif kind == b"tRNS":
            trns = body
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
    if depth != 8 or interlace or ctype not in (0, 2, 3, 4, 6):
        sys.exit("mkcart.py: %s: only 8-bit, non-interlaced PNGs" % path)
    chans = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    stride = w * chans
    prev = bytearray(stride)
    out = bytearray()
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - chans] if i >= chans else 0
            b = prev[i]
            c = prev[i - chans] if i >= chans else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        for x in range(w):
            px = line[x * chans:(x + 1) * chans]
            if ctype == 0: out += bytes((px[0], px[0], px[0], 255))
            elif ctype == 2: out += bytes((px[0], px[1], px[2], 255))
            elif ctype == 4: out += bytes((px[0], px[0], px[0], px[1]))
            elif ctype == 6: out += bytes(px)
            else:
                k = px[0]
                alpha = trns[k] if trns and k < len(trns) else 255
                out += plte[3 * k:3 * k + 3] + bytes((alpha,))
        prev = line
    return w, h, bytes(out)

def texture(path):
    if path.lower().endswith(".vtex"):
        return open(path, "rb").read()
    w, h, pix = png_rgba(path)
    if not (1 <= w <= 1024 and 1 <= h <= 1024):
        sys.exit("mkcart.py: %s: textures are 1x1 to 1024x1024" % path)
    return b"V32-VTEX" + struct.pack("<II", w, h) + pix

def sound(path):
    if path.lower().endswith(".vsnd"):
        return open(path, "rb").read()
    w = wave.open(path, "rb")
    chans, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
    if width != 2 or rate != 44100 or chans not in (1, 2) or n < 1:
        sys.exit("mkcart.py: %s: sounds are 16-bit PCM at 44100 Hz, mono or stereo" % path)
    frames = w.readframes(n)
    out = bytearray(b"V32-VSND" + struct.pack("<I", n))
    for i in range(n):
        if chans == 1:
            left = right = frames[2 * i:2 * i + 2]
        else:
            left, right = frames[4 * i:4 * i + 2], frames[4 * i + 2:4 * i + 4]
        out += left + right
    return bytes(out)

def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--blank-card":
        open(sys.argv[2], "wb").write(b"V32-MEMC" + bytes(4 * 262144))
        return
    if len(sys.argv) < 3:
        sys.exit("usage: mkcart.py IN.vbin OUT.v32 [TEXTURE.png|.vtex ...] [SOUND.wav|.vsnd ...]")
    vbin = open(sys.argv[1], "rb").read()
    files = sys.argv[3:]
    texs = [texture(p) for p in files if not p.lower().endswith((".wav", ".vsnd"))]
    snds = [sound(p) for p in files if p.lower().endswith((".wav", ".vsnd"))]
    video, audio = b"".join(texs), b"".join(snds)
    hdr = b"V32-CART" + struct.pack("<II", 1, 0) + b"V32BASIC test".ljust(64, b"\0")
    hdr += struct.pack("<II", 1, 0)            # ROM version and revision
    hdr += struct.pack("<II", len(texs), len(snds))
    prog = 128
    vstart = prog + len(vbin)
    astart = vstart + len(video)
    hdr += struct.pack("<IIIIII", prog, len(vbin), vstart, len(video), astart, len(audio))
    hdr = hdr.ljust(128, b"\0")
    open(sys.argv[2], "wb").write(hdr + vbin + video + audio)

main()
