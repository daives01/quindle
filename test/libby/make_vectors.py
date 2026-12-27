"""Writes Vectors.h: made-up keys, and results computed without the firmware's code.

uv run --with cryptography python test/libby/make_vectors.py > test/libby/Vectors.h
"""

import base64
import datetime
import hashlib
import os
import re
import uuid
import xml.etree.ElementTree as ET

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.x509.oid import NameOID


def b64(data):
    return base64.b64encode(data).decode()


def canonical(element):
    """The ADEPT byte form, from namespace-resolved names."""

    def string(value):
        data = value.encode()
        return len(data).to_bytes(2, "big") + data

    def walk(node):
        namespace, _, local = node.tag.rpartition("}")
        out = b"\x01" + string(namespace[1:]) if namespace else b""
        out += string(local)
        for key in sorted(node.attrib):
            out += b"\x05" + string("") + string(key) + string(node.attrib[key])
        out += b"\x02"
        for text, child in [(node.text, None)] + [(c.tail, c) for c in node]:
            if child is not None:
                out += walk(child)
            if text and text.strip():
                out += b"\x04" + string(text.strip())
        return out + b"\x03"

    return walk(element)


def pkcs8(key):
    return key.private_bytes(
        serialization.Encoding.DER, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())


def certificate(key):
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "Quindle test")])
    start = datetime.datetime(2026, 1, 1)
    built = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key())
             .serial_number(1).not_valid_before(start).not_valid_after(start + datetime.timedelta(days=36500))
             .sign(key, hashes.SHA256()))
    return built.public_bytes(serialization.Encoding.DER)


DOCUMENT = (
    '<a:request xmlns:a="http://ns.adobe.com/adept" kind="x &amp; y" alpha="1">\n'
    '  <a:user>  urn:uuid:1  </a:user><plain>no space</plain>\n'
    '  <token xmlns="http://ns.adobe.com/adept" auth="user"><inner xmlns:dc="http://purl.org/dc/elements/1.1/">'
    '<dc:title>Caf\u00e9 &lt;1&gt;</dc:title><empty/></inner></token><after/>\n'
    '</a:request>')

user = "urn:uuid:11111111-2222-4333-8444-555555555555"
ids = {name: uuid.UUID(hashlib.md5(name.encode()).hexdigest()) for name in ("device", "fulfillment", "voucher")}
license_key = rsa.generate_private_key(65537, 1024)
signing_key = rsa.generate_private_key(65537, 1024)
service_key = rsa.generate_private_key(65537, 1024)
book_key = os.urandom(16)

digest = hashlib.sha1(canonical(ET.fromstring(DOCUMENT))).digest()
block = b"\x00\x01" + b"\xff" * 105 + b"\x00" + digest
numbers = signing_key.private_numbers()
signature = pow(int.from_bytes(block, "big"), numbers.d, numbers.public_numbers.n).to_bytes(128, "big")


def rights(key_type, padded=True):
    wrapped = license_key.public_key().encrypt(book_key, padding.PKCS1v15())
    attribute = ""
    if key_type is not None:
        hashed = hashlib.sha256(key_type.encode()).digest()
        lead = re.match(r"\s*([+-]?\d+)", key_type)
        turn = int(lead[1]) % 16 if lead else 0
        aes = hashed[2 * turn:2 * turn + 16 - turn] + hashed[turn:2 * turn]
        iv = bytes(a ^ b ^ c for a, b, c in zip(*(ids[n].bytes for n in ("device", "fulfillment", "voucher"))))
        encryptor = Cipher(algorithms.AES(aes), modes.CBC(iv)).encryptor()
        wrapped = encryptor.update(wrapped + (b"\x10" * 16 if padded else b"")) + encryptor.finalize()
        attribute = f' keyType="{key_type}"'
    return (
        '<?xml version="1.0"?>\n<adept:rights xmlns:adept="http://ns.adobe.com/adept">'
        '<licenseToken xmlns="http://ns.adobe.com/adept">'
        f"<user>{user}</user>" + "".join(f"<{n}>urn:uuid:{i}</{n}>" for n, i in ids.items()) +
        f"<encryptedKey{attribute}>{b64(wrapped)}</encryptedKey>"
        "<licenseURL>https://license.test/adept</licenseURL>"
        "<permissions><display><until>2030-01-02T03:04:05Z</until></display></permissions>"
        "</licenseToken></adept:rights>")


print("// Written by make_vectors.py. The keys and accounts are made up.\n#pragma once\n\nnamespace vectors {\n")
print("// clang-format off")
values = {
    "DOCUMENT": DOCUMENT,
    "CANONICAL": b64(canonical(ET.fromstring(DOCUMENT))),
    "HASH": b64(digest),
    "SIGNATURE": b64(signature),
    "USER": user,
    "LICENSE_KEY": b64(pkcs8(license_key)),
    "SIGNING_KEY": b64(pkcs8(signing_key)),
    "SIGNING_CERT": b64(certificate(signing_key)),
    "SERVICE_KEY": b64(pkcs8(service_key)),
    "SERVICE_CERT": b64(certificate(service_key)),
    "BOOK_KEY": b64(book_key),
    "RIGHTS_PLAIN": rights(None),
    "RIGHTS_TYPED": rights("7 days"),
    "RIGHTS_NEGATIVE": rights("-3"),
    "RIGHTS_UNNUMBERED": rights("loan", padded=False),
}
for name, value in values.items():
    print(f'inline constexpr char {name}[] = R"~({value})~";')
print("// clang-format on\n\n}  // namespace vectors")
