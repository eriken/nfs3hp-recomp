#!/usr/bin/env python3
"""Convert a user-supplied Windows disc icon; artwork stays in the private cache."""
import argparse
from pathlib import Path
import struct
import subprocess
import zlib


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind+data) & 0xffffffff)


def normalize_alpha(path):
    raw = path.read_bytes()
    if raw[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('Expected a PNG icon.')
    offset, compressed, header = 8, bytearray(), None
    while offset < len(raw):
        size = struct.unpack_from('>I', raw, offset)[0]
        kind, data = raw[offset+4:offset+8], raw[offset+8:offset+8+size]
        if kind == b'IHDR': header = data
        if kind == b'IDAT': compressed.extend(data)
        offset += size+12
    width,height,bits,color,compression,filtering,interlace = struct.unpack('>IIBBBBB', header)
    if (bits,color,compression,filtering,interlace) != (8,6,0,0,0):
        raise ValueError('Expected a non-interlaced RGBA icon.')
    stride = width*4
    decoded = zlib.decompress(compressed)
    pixels, previous = bytearray(), bytearray(stride)
    for y in range(height):
        method = decoded[y*(stride+1)]
        row = bytearray(decoded[y*(stride+1)+1:(y+1)*(stride+1)])
        for x in range(stride):
            left = row[x-4] if x >= 4 else 0
            above = previous[x]
            upper_left = previous[x-4] if x >= 4 else 0
            if method == 0: predictor = 0
            elif method == 1: predictor = left
            elif method == 2: predictor = above
            elif method == 3: predictor = (left+above)//2
            elif method == 4:
                p = left+above-upper_left
                distances = (abs(p-left),abs(p-above),abs(p-upper_left))
                predictor = (left,above,upper_left)[distances.index(min(distances))]
            else: raise ValueError('Unknown PNG filter.')
            row[x] = (row[x]+predictor) & 255
        pixels.extend(row)
        previous = row
    maximum = max(pixels[3::4], default=0)
    # Some legacy ICO decoders retain a four-bit opacity range in an 8-bit PNG.
    # Preserve the AND-mask transparency while restoring opaque pixels to 255.
    if not 0 < maximum <= 15:
        return False
    for x in range(3,len(pixels),4): pixels[x] = pixels[x]*255//maximum
    rows = b''.join(b'\0'+pixels[y*stride:(y+1)*stride] for y in range(height))
    path.write_bytes(raw[:8]+chunk(b'IHDR',header)+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b''))
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ico', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    png, bmp = args.output/'Game.png', args.output/'Game.bmp'
    subprocess.run(['/usr/bin/sips','-s','format','png',str(args.ico),'--out',str(png)],check=True)
    normalize_alpha(png)
    subprocess.run(['/usr/bin/sips','-s','format','bmp',str(png),'--out',str(bmp)],check=True)

if __name__ == '__main__': main()
