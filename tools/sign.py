import struct, sys, hashlib

def align(v, a):
    return (v + a - 1) & ~(a - 1)

def sign(path, ent_path=None):
    data = bytearray(open(path, 'rb').read())
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = struct.unpack_from('<IiiIIIII', data, 0)
    assert magic == 0xfeedfacf, hex(magic)
    off = 32
    segs = []
    cs_idx = None
    for i in range(ncmds):
        cmd, cmdsize = struct.unpack_from('<II', data, off)
        if cmd == 0x19:  # LC_SEGMENT_64
            segname = data[off+8:off+24].split(b'\0')[0].decode()
            vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects, sflags = struct.unpack_from('<QQQQIIII', data, off+24)
            segs.append((segname, off, vmaddr, vmsize, fileoff, filesize))
        elif cmd == 0x1d:
            cs_idx = i
        off += cmdsize
    assert cs_idx is None, 'already signed'
    first_off = min([s[4] for s in segs if s[4] > 0] + [0x4000])
    lc_end = 32 + sizeofcmds
    assert lc_end + 16 <= first_off, 'no space for LC_CODE_SIGNATURE'
    cs_cmd_off = lc_end
    struct.pack_into('<II', data, cs_cmd_off, 0x1d, 16)
    struct.pack_into('<II', data, cs_cmd_off + 8, 0, 0)
    struct.pack_into('<II', data, 16, ncmds + 1, sizeofcmds + 16)
    file_end = len(data)
    dataoff = align(file_end, 16)
    if dataoff > file_end:
        data += b'\0' * (dataoff - file_end)

    ident = path.replace('\\', '/').split('/')[-1].encode() + b'\0'
    req = struct.pack('>III', 0xfade0c01, 12, 0)
    req_hash = hashlib.sha256(req).digest()

    ent_blob = b''
    if ent_path:
        raw = open(ent_path, 'rb').read()
        ent_blob = struct.pack('>II', 0xfade7171, 8 + len(raw)) + raw
    n_special = 5 if ent_blob else 2

    text = [s for s in segs if s[0] == '__TEXT'][0]
    exec_base = 0
    exec_limit = text[3]

    hdr_size = 88
    special_off = align(hdr_size + len(ident), 8)
    hash_off = special_off + n_special * 32
    code_limit = dataoff
    page = 4096
    n_code = (code_limit + page - 1) // page
    cd_len = hash_off + n_code * 32
    n_blobs = 4 if ent_blob else 3
    sb_len = 12 + n_blobs * 8 + cd_len + len(req) + 8 + len(ent_blob)

    sig_end = dataoff + sb_len
    le = [s for s in segs if s[0] == '__LINKEDIT'][0]
    le_off = le[1]
    le_fileoff = le[4]
    new_filesize = sig_end - le_fileoff
    new_vmsize = align(new_filesize, 0x4000)
    struct.pack_into('<QQ', data, le_off + 24 + 8, new_vmsize, le_fileoff)
    struct.pack_into('<Q', data, le_off + 24 + 8 + 16, new_filesize)
    struct.pack_into('<II', data, cs_cmd_off + 8, dataoff, sb_len)

    assert len(data) == dataoff
    code_hashes = b''
    for i in range(n_code):
        chunk = bytes(data[i*page:(i+1)*page])
        code_hashes += hashlib.sha256(chunk).digest()

    cd = bytearray()
    cd += struct.pack('>IIIIIIIII', 0xfade0c02, cd_len, 0x20400, 0x2, hash_off, hdr_size, n_special, n_code, code_limit)
    cd += struct.pack('>BBBB', 32, 2, 0, 12)
    cd += struct.pack('>I', 0)  # spare2
    cd += struct.pack('>I', 0)  # scatterOffset
    cd += struct.pack('>I', 0)  # teamOffset
    cd += struct.pack('>I', 0)  # spare3
    cd += struct.pack('>Q', 0)  # codeLimit64
    cd += struct.pack('>QQQ', exec_base, exec_limit, 0)
    assert len(cd) == hdr_size
    cd += ident
    while len(cd) < special_off:
        cd += b'\0'
    # special slots in memory order: -5 (entitlements), -4, -3, -2 (requirements), -1 (Info)
    z = b'\0' * 32
    if ent_blob:
        cd += hashlib.sha256(ent_blob).digest()
        cd += z  # -4 Application
        cd += z  # -3 ResourceDir
        cd += req_hash  # -2 Requirements
        cd += z  # -1 Info.plist
    else:
        cd += req_hash
        cd += z
    cd += code_hashes
    assert len(cd) == cd_len, (len(cd), cd_len)

    sb = bytearray()
    sb += struct.pack('>III', 0xfade0cc0, sb_len, n_blobs)
    off_cd = 12 + n_blobs * 8
    off_req = off_cd + cd_len
    off_cms = off_req + len(req)
    off_ent = off_cms + 8
    sb += struct.pack('>II', 0, off_cd)
    sb += struct.pack('>II', 2, off_req)
    if ent_blob:
        sb += struct.pack('>II', 5, off_ent)
    sb += struct.pack('>II', 0x10000, off_cms)
    sb += cd + req + struct.pack('>II', 0xfade0b01, 8) + ent_blob
    assert len(sb) == sb_len, (len(sb), sb_len)
    data += sb
    open(path, 'wb').write(data)
    print('signed', path, 'dataoff', dataoff, 'size', sb_len, 'entitlements', bool(ent_blob))

if __name__ == '__main__':
    sign(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
