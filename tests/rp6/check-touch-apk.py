"""Verify a touch-only review build against its native reference APK."""
import argparse
import hashlib
from pathlib import Path
import struct
import zipfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('reference', type=Path)
parser.add_argument('review', type=Path)
args = parser.parse_args()
expected = {'libskate3.so', 'librexruntime.so', 'libc++_shared.so',
            'libhook_impl.so', 'libmain_hook.so'}
def payload(apk):
    result = {}
    with zipfile.ZipFile(apk) as archive:
        names = archive.namelist()
        assert len(names) == len(set(names)), 'duplicate ZIP entries'
        assert not any(n.startswith('assets/') and n.lower().endswith(
            ('.xex', '.xexp', '.iso', '.big')) for n in names), 'retail data in APK'
        libraries = [n for n in names if n.startswith('lib/') and n.endswith('.so')]
        assert {Path(n).name for n in libraries} == expected
        for name in libraries:
            assert name.startswith('lib/arm64-v8a/'), name
            data = archive.read(name)
            assert data[:6] == b'\x7fELF\x02\x01', name
            assert struct.unpack_from('<H', data, 18)[0] == 183, name
            offset = struct.unpack_from('<Q', data, 32)[0]
            stride, count = struct.unpack_from('<HH', data, 54)
            loads = 0
            for i in range(count):
                segment = offset + i * stride
                if struct.unpack_from('<I', data, segment)[0] == 1:
                    assert struct.unpack_from('<Q', data, segment + 48)[0] >= 16384, name
                    loads += 1
            assert loads
            result[name] = hashlib.sha256(data).hexdigest()
        assets = [n for n in names if n.startswith('assets/') and not n.endswith('/')]
        assert 'assets/mods/seiyu/base.obj' in assets
        assert 'assets/mods/seiyu/texture_diffuse.png' in assets
        for name in assets:
            result[name] = hashlib.sha256(archive.read(name)).hexdigest()
    return result
assert payload(args.reference) == payload(args.review), 'Native libraries or bundled mods changed'
with zipfile.ZipFile(args.review) as archive:
    icons = [n for n in archive.namelist() if n.startswith('res/drawable/touch_art_')]
    assert len(icons) == 10, icons
print('PASS: all five native libraries and every bundled asset match the reference APK byte-for-byte.')
print('PASS: ARM64, 16 KB ELF load-segment alignment, ten vector resources, no retail game files.')
print('Review SHA-256:', hashlib.sha256(args.review.read_bytes()).hexdigest())
