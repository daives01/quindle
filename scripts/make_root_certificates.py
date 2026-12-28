"""Writes src/libby/RootCertificates.h from Mozilla's list.

uv run --no-project --with certifi==2025.1.31 --with cryptography python scripts/make_root_certificates.py

The reader has no room for the whole list. These are the public authorities
that sign for Libby, OverDrive, Adobe, GitHub (firmware updates) and the
content networks they use, with spares, since a service may change its
authority at any time. The roots of Go Daddy and Starfield are missing: wolfSSL
refuses their serial number, 0.
"""

import certifi
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.x509.oid import NameOID

WANTED = """
DigiCert Global Root CA
DigiCert Global Root G2
DigiCert Global Root G3
DigiCert High Assurance EV Root CA
DigiCert TLS RSA4096 Root G5
Amazon Root CA 1
Amazon Root CA 2
Amazon Root CA 3
Amazon Root CA 4
ISRG Root X1
ISRG Root X2
GTS Root R1
GTS Root R4
GlobalSign
GlobalSign Root CA
USERTrust RSA Certification Authority
USERTrust ECC Certification Authority
Sectigo Public Server Authentication Root R46
Sectigo Public Server Authentication Root E46
COMODO RSA Certification Authority
IdenTrust Commercial Root CA 1
""".strip().splitlines()

with open(certifi.where(), "rb") as source:
    roots = x509.load_pem_x509_certificates(source.read())


def name(certificate):
    names = certificate.subject.get_attributes_for_oid(NameOID.COMMON_NAME)
    return names[0].value if names else ""


chosen = sorted((c for c in roots if name(c) in WANTED), key=lambda c: (name(c), c.serial_number))
missing = set(WANTED) - {name(c) for c in chosen}

with open("src/libby/RootCertificates.h", "w") as out:
    out.write("// Written by scripts/make_root_certificates.py.\n#pragma once\n\nnamespace libby {\n\n"
              "// clang-format off\ninline constexpr char ROOT_CERTIFICATES[] =\n")
    for certificate in chosen:
        out.write(f"    // {name(certificate)}, until {certificate.not_valid_after_utc:%Y-%m-%d}, SHA-256 "
                  f"{certificate.fingerprint(hashes.SHA256()).hex()[:16]}\n")
        for line in certificate.public_bytes(serialization.Encoding.PEM).decode().splitlines():
            out.write(f'    "{line}\\n"\n')
    out.write("    ;\n// clang-format on\n\n}  // namespace libby\n")
print(len(chosen), "roots; not in the list any more:", ", ".join(sorted(missing)) or "none")
