"""Build a flat APT repository (Cydia / Sileo / Zebra / Irisin) from .deb files.

usage: python mkrepo.py <output_dir> <deb> [<deb> ...]

Writes into <output_dir>:
  debs/<deb files>   every passed package (only the highest version per package
                     name is indexed, older files are still copied for direct links)
  Packages           APT index
  Packages.gz/.bz2   compressed indexes
  Release            repo metadata + hashes (unsigned)
  index.html         small landing page (from tools/repo_index.html)
"""
import bz2
import gzip
import hashlib
import io
import os
import re
import shutil
import sys
import tarfile

HERE = os.path.dirname(os.path.abspath(__file__))


def read_ar(data):
    if data[:8] != b'!<arch>\n':
        raise ValueError('not an ar archive')
    off = 8
    out = []
    while off + 60 <= len(data):
        hdr = data[off:off + 60]
        off += 60
        name = hdr[:16].decode('ascii', 'replace').strip().rstrip('/')
        size = int(hdr[48:58].decode('ascii').strip())
        body = data[off:off + size]
        off += size + (size % 2)
        out.append((name, body))
    return out


def extract_control(deb_path):
    members = dict(read_ar(open(deb_path, 'rb').read()))
    ctrl = None
    for name, body in members.items():
        if name.startswith('control.tar'):
            if name.endswith('.gz'):
                raw = gzip.decompress(body)
            elif name.endswith('.xz'):
                import lzma
                raw = lzma.decompress(body)
            elif name.endswith('.bz2'):
                raw = bz2.decompress(body)
            else:
                raw = body
            with tarfile.open(fileobj=io.BytesIO(raw)) as tf:
                for m in tf.getmembers():
                    if m.name.lstrip('./') == 'control':
                        ctrl = tf.extractfile(m).read().decode('utf-8')
                        break
            break
    if ctrl is None:
        raise ValueError('no control file in %s' % deb_path)
    return ctrl


def parse_control(text):
    fields = []
    for line in text.splitlines():
        if not line.strip():
            continue
        if line[0] in ' \t' and fields:
            fields[-1][1] += '\n' + line
        else:
            k, _, v = line.partition(':')
            fields.append([k.strip(), v.strip()])
    return fields


def get_field(fields, key, default=''):
    for k, v in fields:
        if k.lower() == key.lower():
            return v
    return default


def deb_version_key(v):
    def part(s):
        out = []
        for piece in re.findall(r'\d+|\D+', s):
            if piece.isdigit():
                out.append((0, int(piece), ''))
            else:
                out.append((1, 0, piece))
        return out
    epoch = 0
    if ':' in v:
        e, v = v.split(':', 1)
        epoch = int(e) if e.isdigit() else 0
    if '-' in v:
        upstream, revision = v.rsplit('-', 1)
    else:
        upstream, revision = v, ''
    return (epoch, part(upstream), part(revision))


def hash_file(path):
    data = open(path, 'rb').read()
    return {
        'size': len(data),
        'md5': hashlib.md5(data).hexdigest(),
        'sha1': hashlib.sha1(data).hexdigest(),
        'sha256': hashlib.sha256(data).hexdigest(),
        'sha512': hashlib.sha512(data).hexdigest(),
    }


def make_packages(debs, out_dir):
    packages = {}
    for path in debs:
        fields = parse_control(extract_control(path))
        name = get_field(fields, 'Package')
        version = get_field(fields, 'Version')
        if not name or not version:
            raise ValueError('bad control in %s' % path)
        cur = packages.get(name)
        if cur is None or deb_version_key(version) > deb_version_key(cur['version']):
            packages[name] = {'path': path, 'fields': fields, 'version': version}
    entries = []
    for name in sorted(packages):
        info = packages[name]
        fields = info['fields']
        base = os.path.basename(info['path'])
        dst = os.path.join(out_dir, 'debs', base)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(info['path'], dst)
        h = hash_file(dst)
        desc = get_field(fields, 'Description')
        lines = ['Package: ' + name]
        for k, v in fields:
            if k.lower() in ('package', 'description', 'installed-size'):
                continue
            lines.append('%s: %s' % (k, v))
        if not any(k.lower() == 'installed-size' for k, _ in fields):
            inst = get_field(fields, 'Installed-Size')
        else:
            inst = get_field(fields, 'Installed-Size')
        if inst:
            lines.append('Installed-Size: ' + inst)
        lines += [
            'Filename: debs/' + base,
            'Size: %d' % h['size'],
            'MD5sum: ' + h['md5'],
            'SHA1: ' + h['sha1'],
            'SHA256: ' + h['sha256'],
            'SHA512: ' + h['sha512'],
        ]
        if desc:
            lines.append('Description: ' + desc)
        entries.append('\n'.join(lines))
    return '\n\n'.join(entries) + '\n', packages


def make_release(index_data, out_dir, version):
    names = ['Packages', 'Packages.gz', 'Packages.bz2']
    entries = []
    for n in names:
        p = os.path.join(out_dir, n)
        data = open(p, 'rb').read()
        entries.append((n, len(data), hashlib.md5(data).hexdigest(),
                        hashlib.sha1(data).hexdigest(),
                        hashlib.sha256(data).hexdigest(),
                        hashlib.sha512(data).hexdigest()))
    lines = [
        'Origin: OTADisabler',
        'Label: OTADisabler (iOS 27)',
        'Suite: stable',
        'Version: ' + version,
        'Codename: ios',
        'Architectures: iphoneos-arm64e iphoneos-arm64 iphoneos-arm',
        'Components: main',
        'Description: OTADisabler (iOS 27) - OTA update blocker for roothide / Irisin',
        'Support: https://github.com/H1DDENADM1N/OTADisabler-iOS27/issues',
    ]
    for title, idx in (('MD5Sum', 2), ('SHA1', 3), ('SHA256', 4), ('SHA512', 5)):
        lines.append(title + ':')
        for e in entries:
            lines.append(' %s %d %s' % (e[idx], e[1], e[0]))
    return '\n'.join(lines) + '\n'


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    out_dir = sys.argv[1]
    debs = sys.argv[2:]
    os.makedirs(out_dir, exist_ok=True)
    packages_txt, packages = make_packages(debs, out_dir)
    raw = packages_txt.encode('utf-8')
    open(os.path.join(out_dir, 'Packages'), 'wb').write(raw)
    with open(os.path.join(out_dir, 'Packages.gz'), 'wb') as f:
        f.write(gzip.compress(raw, compresslevel=9, mtime=0))
    with open(os.path.join(out_dir, 'Packages.bz2'), 'wb') as f:
        f.write(bz2.compress(raw, compresslevel=9))
    top = max(packages.values(), key=lambda x: deb_version_key(x['version'])) if packages else None
    version = top['version'] if top else '0'
    open(os.path.join(out_dir, 'Release'), 'w', encoding='utf-8', newline='\n').write(
        make_release(raw, out_dir, version))
    open(os.path.join(out_dir, '.nojekyll'), 'wb').write(b'')
    open(os.path.join(out_dir, '.gitattributes'), 'w', encoding='utf-8', newline='\n').write(
        'Packages text eol=lf\nRelease text eol=lf\nindex.html text eol=lf\n'
        '*.deb binary\n*.gz binary\n*.bz2 binary\n')
    tpl_path = os.path.join(HERE, 'repo_index.html')
    if os.path.isfile(tpl_path):
        tpl = open(tpl_path, encoding='utf-8').read()
        rows = []
        for name in sorted(packages):
            info = packages[name]
            desc = get_field(info['fields'], 'Description').split('\n')[0]
            deb = os.path.basename(info['path'])
            rows.append(
                '<div class="pkg"><div><div class="pname">%s <span class="ver">%s</span></div>'
                '<div class="pdesc">%s</div></div>'
                '<a class="btn small" href="debs/%s">下载 .deb</a></div>'
                % (name, info['version'], desc.replace('&', '&amp;').replace('<', '&lt;'), deb))
        html = (tpl.replace('{{VERSION}}', version)
                   .replace('{{PACKAGES}}', '\n'.join(rows))
                   .replace('{{DEB}}', os.path.basename(top['path']) if top else '#'))
        open(os.path.join(out_dir, 'index.html'), 'w', encoding='utf-8', newline='\n').write(html)
    print('repo %s: %d package(s), latest %s' % (out_dir, len(packages), version))
    return 0


if __name__ == '__main__':
    sys.exit(main())
