"""Build a Debian package (.deb) for iOS (roothide / iphoneos-arm64e) from a staged root.

usage: python mkdeb.py <staged_root_with_DEBIAN> <output.deb>

The staged root must contain DEBIAN/control and the package payload.  DEBIAN
scripts (preinst/postinst/prerm/postrm) are included in control.tar.gz, all
other paths go to data.tar.gz.  Uses ar(5) + gzip, like dpkg-deb.
"""
import io
import os
import sys
import tarfile
import time
import gzip

# ar member timestamps are deterministic for reproducible builds
MTIME = 1767225600  # 2026-01-01 00:00:00 UTC


def add_bytes(tar, name, data, mode):
    ti = tarfile.TarInfo(name)
    ti.size = len(data)
    ti.mode = mode
    ti.uid = 0
    ti.gid = 0
    ti.uname = 'root'
    ti.gname = 'wheel'
    ti.mtime = MTIME
    tar.addfile(ti, io.BytesIO(data))


def add_dir(tar, name, mode=0o755):
    ti = tarfile.TarInfo(name)
    ti.type = tarfile.DIRTYPE
    ti.mode = mode
    ti.uid = 0
    ti.gid = 0
    ti.uname = 'root'
    ti.gname = 'wheel'
    ti.mtime = MTIME
    tar.addfile(ti)


def build_tar_gz(entries, compresslevel=9):
    """entries: list of (arcname, mode, data|None for dir)"""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w', format=tarfile.GNU_FORMAT) as tar:
        for name, mode, data in entries:
            if data is None:
                add_dir(tar, name, mode)
            else:
                add_bytes(tar, name, data, mode)
    raw = buf.getvalue()
    out = io.BytesIO()
    with gzip.GzipFile(fileobj=out, mode='wb', compresslevel=compresslevel, mtime=MTIME) as gz:
        gz.write(raw)
    return out.getvalue()


def ar_member(name, data):
    hdr = ('%-16s%-12d%-6d%-6d%-8s%-10d`\n' % (name, MTIME, 0, 0, '100644', len(data))).encode('ascii')
    assert len(hdr) == 60
    out = hdr + data
    if len(data) % 2 == 1:
        out += b'\n'
    return out


def main():
    root, out_path = sys.argv[1], sys.argv[2]
    debian = os.path.join(root, 'DEBIAN')
    control = open(os.path.join(debian, 'control'), 'rb').read()
    if not control.endswith(b'\n'):
        control += b'\n'

    # control.tar.gz
    centries = [('./', 0o755, None), ('./control', 0o644, control)]
    for name in ('preinst', 'postinst', 'prerm', 'postrm', 'extrainst_', 'conffiles'):
        p = os.path.join(debian, name)
        if os.path.isfile(p):
            mode = 0o755 if name in ('preinst', 'postinst', 'prerm', 'postrm', 'extrainst_') else 0o644
            centries.append(('./' + name, mode, open(p, 'rb').read()))
    control_tar = build_tar_gz(centries)

    # data.tar.gz
    dentries = [('./', 0o755, None)]
    dirs_seen = set(['./'])
    all_files = []
    for dirpath, dirnames, filenames in os.walk(root):
        rel = os.path.relpath(dirpath, root)
        rel_posix = rel.replace(os.sep, '/')
        if rel_posix == 'DEBIAN' or rel_posix.startswith('DEBIAN/'):
            dirnames[:] = []
            continue
        if rel_posix == '.':
            dirnames[:] = [d for d in dirnames if d != 'DEBIAN']
            continue
        arc_dir = './' + rel_posix + '/'
        if arc_dir not in dirs_seen:
            dentries.append((arc_dir, 0o755, None))
            dirs_seen.add(arc_dir)
        for fn in sorted(filenames):
            full = os.path.join(dirpath, fn)
            arc = './' + os.path.relpath(full, root).replace(os.sep, '/')
            # host filesystems (NTFS) cannot carry the exec bit - derive modes
            if arc.startswith('./usr/libexec/') or arc.endswith('.dylib') or arc.endswith('.so'):
                mode = 0o755
            else:
                mode = 0o644
            all_files.append((arc, mode, full))
    all_files.sort(key=lambda x: x[0])
    for arc, mode, full in all_files:
        dentries.append((arc, mode, open(full, 'rb').read()))
    data_tar = build_tar_gz(dentries)

    deb = io.BytesIO()
    deb.write(b'!<arch>\n')
    deb.write(ar_member('debian-binary', b'2.0\n'))
    deb.write(ar_member('control.tar.gz', control_tar))
    deb.write(ar_member('data.tar.gz', data_tar))

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, 'wb') as f:
        f.write(deb.getvalue())
    print('wrote %s (%d bytes)' % (out_path, len(deb.getvalue())))


if __name__ == '__main__':
    main()
