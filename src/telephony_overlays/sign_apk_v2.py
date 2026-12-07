#!/usr/bin/env python3
"""4-byte zipalign + APK Signature Scheme v2 signer using openssl."""
import hashlib
import os
import struct
import subprocess
import sys
import tempfile

APK_SIG_BLOCK_MAGIC = b"APK Sig Block 42"
APK_SIG_V2_BLOCK_ID = 0x7109871A
ALG_RSA_PKCS1_V15_SHA256 = 0x0103
CHUNK_SIZE = 1024 * 1024


def lp(data: bytes) -> bytes:
    """Length-prefixed uint32 byte sequence."""
    return struct.pack("<I", len(data)) + data


def align_and_split_zip(raw: bytes) -> tuple[bytes, bytes, bytes]:
    """Re-pack local entries with uncompressed entries 4-byte aligned."""
    eocd_off = raw.rfind(b"PK\x05\x06")
    if eocd_off < 0:
        raise ValueError("EOCD not found")
    if eocd_off + 22 != len(raw):
        # Strip comment if any
        raw = raw[: eocd_off + 22]

    (
        _sig,
        _disk,
        _cd_disk,
        num_entries_disk,
        num_entries,
        cd_size,
        cd_offset,
        _comment_len,
    ) = struct.unpack("<IHHHHIIH", raw[eocd_off : eocd_off + 22])

    cd = raw[cd_offset : cd_offset + cd_size]
    pos = 0
    new_entries = bytearray()
    new_cd = bytearray()

    while pos < len(cd):
        if cd[pos : pos + 4] != b"PK\x01\x02":
            raise ValueError("Bad CD header signature")
        (
            _sig,
            ver_made,
            ver_need,
            flags,
            method,
            mtime,
            mdate,
            crc,
            comp_sz,
            uncomp_sz,
            fn_len,
            ext_len,
            cmt_len,
            disk_start,
            int_attr,
            ext_attr,
            local_off,
        ) = struct.unpack("<IHHHHHHIIIHHHHHII", cd[pos : pos + 46])

        cd_tail_start = pos + 46
        fname = cd[cd_tail_start : cd_tail_start + fn_len]
        ext = cd[cd_tail_start + fn_len : cd_tail_start + fn_len + ext_len]
        cmt = cd[cd_tail_start + fn_len + ext_len : cd_tail_start + fn_len + ext_len + cmt_len]
        pos = cd_tail_start + fn_len + ext_len + cmt_len

        if raw[local_off : local_off + 4] != b"PK\x03\x04":
            raise ValueError("Bad local header signature")
        l_fn_len, l_ext_len = struct.unpack("<HH", raw[local_off + 26 : local_off + 30])
        data_start = local_off + 30 + l_fn_len + l_ext_len
        data_end = data_start + comp_sz
        file_data = raw[data_start:data_end]

        new_local_off = len(new_entries)
        l_ext = raw[local_off + 30 + l_fn_len : data_start]
        if method == 0:
            # Align stored data start to 4-byte boundary (PAGE_SIZE for .arsc = 4 is required)
            align = 4096 if fname == b"resources.arsc" else 4
            hdr_len = 30 + len(fname) + len(l_ext)
            rem = (new_local_off + hdr_len) % align
            if rem != 0:
                pad = (align - rem) % align
                l_ext = l_ext + (b"\x00" * pad)

        new_local_hdr = (
            raw[local_off : local_off + 28]
            + struct.pack("<H", len(l_ext))
            + fname
            + l_ext
        )
        new_entries.extend(new_local_hdr)
        new_entries.extend(file_data)

        new_cd_hdr = (
            cd[cd_tail_start - 46 : cd_tail_start - 4]
            + struct.pack("<I", new_local_off)
            + fname
            + ext
            + cmt
        )
        new_cd.extend(new_cd_hdr)

    eocd = struct.pack(
        "<IHHHHIIH",
        0x06054B50,
        0,
        0,
        num_entries_disk,
        num_entries,
        len(new_cd),
        len(new_entries),
        0,
    )
    return bytes(new_entries), bytes(new_cd), eocd


def compute_v2_digest(entries: bytes, cd: bytes, eocd: bytes) -> bytes:
    chunk_digests = []
    for section in (entries, cd, eocd):
        for off in range(0, len(section), CHUNK_SIZE):
            chunk = section[off : off + CHUNK_SIZE]
            h = hashlib.sha256(b"\xa5" + struct.pack("<I", len(chunk)) + chunk).digest()
            chunk_digests.append(h)
    top = b"\x5a" + struct.pack("<I", len(chunk_digests)) + b"".join(chunk_digests)
    return hashlib.sha256(top).digest()


def sign_v2(unsigned_apk: str, signed_apk: str, key_pem: str, cert_der: str) -> None:
    raw = open(unsigned_apk, "rb").read()
    entries, cd, eocd = align_and_split_zip(raw)

    # Pad end of entries section to 4096 bytes for clean APK Signing Block alignment
    pad_rem = len(entries) % 4096
    if pad_rem:
        # Must not break zip structure -> zip entries end cleanly, padding goes INSIDE APK Signing Block
        pass

    digest = compute_v2_digest(entries, cd, eocd)
    cert_bytes = open(cert_der, "rb").read()
    pub_der = subprocess.check_output(
        ["openssl", "x509", "-inform", "DER", "-in", cert_der, "-pubkey", "-noout"]
    )
    spki_der = subprocess.check_output(
        ["openssl", "pkey", "-pubin", "-outform", "DER"], input=pub_der
    )

    digests_seq = lp(lp(struct.pack("<I", ALG_RSA_PKCS1_V15_SHA256) + lp(digest)))
    certs_seq = lp(lp(cert_bytes))
    attrs_seq = lp(b"")
    signed_data = digests_seq + certs_seq + attrs_seq

    with tempfile.NamedTemporaryFile(delete=False) as tf:
        tf.write(signed_data)
        tf_path = tf.name
    try:
        sig_bytes = subprocess.check_output(
            ["openssl", "dgst", "-sha256", "-sign", key_pem, tf_path]
        )
    finally:
        os.unlink(tf_path)

    sigs_seq = lp(lp(struct.pack("<I", ALG_RSA_PKCS1_V15_SHA256) + lp(sig_bytes)))
    signer = lp(signed_data) + sigs_seq + lp(spki_der)
    v2_value = lp(lp(signer))

    # Build pairs: v2 block + Android padding block (0x42726577) so total block aligns cleanly
    v2_pair = struct.pack("<QI", 4 + len(v2_value), APK_SIG_V2_BLOCK_ID) + v2_value
    pairs = bytearray(v2_pair)

    # Total APK size before CD must hold entries + 8 (size prefix) + pairs + 24 (footer)
    # Add Verity/APK padding block 0x42726577 to align CD start to 4096 bytes (standard apksigner behavior)
    cur_total = len(entries) + 8 + len(pairs) + 24
    rem = cur_total % 4096
    if rem != 0:
        need = 4096 - rem
        if need < 12:
            need += 4096
        verity_pad_len = need - 12  # 8 bytes uint64 len + 4 bytes uint32 id + payload
        pairs.extend(struct.pack("<QI", 4 + verity_pad_len, 0x42726577) + (b"\x00" * verity_pad_len))

    block_body_size = len(pairs) + 24
    apk_sig_block = (
        struct.pack("<Q", block_body_size)
        + bytes(pairs)
        + struct.pack("<Q", block_body_size)
        + APK_SIG_BLOCK_MAGIC
    )

    new_cd_offset = len(entries) + len(apk_sig_block)
    new_eocd = (
        eocd[:16]
        + struct.pack("<I", new_cd_offset)
        + eocd[20:]
    )

    with open(signed_apk, "wb") as f:
        f.write(entries)
        f.write(apk_sig_block)
        f.write(cd)
        f.write(new_eocd)


def main() -> None:
    if len(sys.argv) != 5:
        print(f"Usage: {sys.argv[0]} <unsigned.apk> <signed.apk> <key.pem> <cert.der>")
        sys.exit(1)
    sign_v2(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4])


if __name__ == "__main__":
    main()
