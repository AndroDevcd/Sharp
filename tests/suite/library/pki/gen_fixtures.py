#!/usr/bin/env python3
# Generates the certificate fixtures of tests/suite/library/pki with openssl: a throwaway PKI of several kinds and deliberately
# broken certificates. Writes the .sharp file given as argv[1]. Run in WSL.
import os, subprocess, sys, shutil, textwrap

OUT = sys.argv[1]
W = "/tmp/pki_fx"
shutil.rmtree(W, ignore_errors=True)
os.makedirs(W)
START = "20250101000000Z"
END = "20450101000000Z"


def sh(cmd, **kw):
    r = subprocess.run(cmd, shell=True, cwd=W, capture_output=True, text=True, **kw)
    if r.returncode != 0:
        print("FAILED:", cmd, "\n", r.stdout, r.stderr)
        sys.exit(1)
    return r.stdout


CONF = """
[ ca ]
default_ca = CA_default
[ CA_default ]
dir = {dir}
database = {dir}/index.txt
new_certs_dir = {dir}/newcerts
serial = {dir}/serial
default_md = {md}
policy = policy_any
unique_subject = no
copy_extensions = none
[ policy_any ]
commonName = optional
organizationName = optional
countryName = optional
[ req ]
distinguished_name = dn
prompt = no
[ dn ]
CN = x
"""

EXT = """
[ root_ca ]
basicConstraints = critical, CA:TRUE{pl}
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
[ inter_ca ]
basicConstraints = critical, CA:TRUE, pathlen:{pathlen}
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
authorityInfoAccess = OCSP;URI:http://ocsp.example.test/, caIssuers;URI:http://ca.example.test/root.crt
crlDistributionPoints = URI:http://crl.example.test/root.crl
[ inter_ca_nopath ]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
[ inter_ca_constrained ]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
nameConstraints = critical, permitted;DNS:corp.test, permitted;email:corp.test, permitted;IP:10.0.0.0/255.0.0.0, excluded;DNS:secret.corp.test
[ leaf_server ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature, keyEncipherment
extendedKeyUsage = serverAuth, clientAuth
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
subjectAltName = DNS:example.test, DNS:www.example.test, DNS:*.wild.example.test, IP:192.0.2.7, IP:2001:db8::1, email:admin@example.test, URI:https://example.test/id
[ leaf_corp ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = serverAuth
subjectAltName = DNS:host.corp.test, IP:10.1.2.3, email:bob@corp.test
[ leaf_corp_secret ]
basicConstraints = critical, CA:FALSE
extendedKeyUsage = serverAuth
subjectAltName = DNS:host.secret.corp.test
[ leaf_outside ]
basicConstraints = critical, CA:FALSE
extendedKeyUsage = serverAuth
subjectAltName = DNS:host.other.test
[ leaf_outside_ip ]
basicConstraints = critical, CA:FALSE
extendedKeyUsage = serverAuth
subjectAltName = DNS:host.corp.test, IP:192.168.1.1
[ leaf_client_only ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = clientAuth
subjectAltName = DNS:example.test
[ leaf_no_sign ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, dataEncipherment
extendedKeyUsage = serverAuth
subjectAltName = DNS:example.test
[ leaf_plain ]
basicConstraints = CA:FALSE
subjectAltName = DNS:example.test
[ leaf_critical_unknown ]
basicConstraints = critical, CA:FALSE
subjectAltName = DNS:example.test
1.2.3.4.5.6 = critical, ASN1:UTF8String:strange
[ leaf_cn_only ]
basicConstraints = critical, CA:FALSE
[ leaf_wild_bad ]
basicConstraints = critical, CA:FALSE
subjectAltName = DNS:*.com, DNS:f*.example.test, DNS:*.*.example.test
[ ca_not_flagged ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, keyCertSign
[ ca_no_certsign ]
basicConstraints = critical, CA:TRUE
keyUsage = critical, digitalSignature
[ ed_leaf ]
basicConstraints = CA:FALSE
subjectAltName = DNS:ed.example.test
"""


def keygen(name, kind):
    if kind == "rsa2048":
        sh(f"openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out {name}.key")
    elif kind == "rsa3072":
        sh(f"openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out {name}.key")
    elif kind == "p256":
        sh(f"openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out {name}.key")
    elif kind == "p384":
        sh(f"openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-384 -out {name}.key")
    elif kind == "ed25519":
        sh(f"openssl genpkey -algorithm ED25519 -out {name}.key")
    else:
        raise Exception(kind)


def mkca(name):
    d = f"{W}/ca_{name}"
    os.makedirs(d + "/newcerts", exist_ok=True)
    open(d + "/index.txt", "w").close()
    open(d + "/serial", "w").write("1000\n")


def write_ext(pl="", pathlen=0):
    open(f"{W}/ext.cnf", "w").write(EXT.replace("{pl}", pl).replace("{pathlen}", str(pathlen)))


def conf_for(ca, md):
    p = f"{W}/ca_{ca}.cnf"
    open(p, "w").write(CONF.format(dir=f"{W}/ca_{ca}", md=md))
    return p


def selfsigned(name, kind, subj, section, md="sha256", extra=""):
    keygen(name, kind)
    sh(f"openssl req -new -key {name}.key -subj '{subj}' -out {name}.csr")
    mkca(name)
    eff = "default" if kind == "ed25519" else md
    cnf = conf_for(name, eff)
    sh(f"openssl ca -batch -selfsign -config {cnf} -keyfile {name}.key -in {name}.csr -out {name}.crt -notext -startdate {START} -enddate {END} -extfile ext.cnf -extensions {section} {extra} -md {eff}")


def issue(name, kind, subj, issuer, section, md="sha256", start=START, end=END, extra="", issuer_kind=None):
    keygen(name, kind)
    sh(f"openssl req -new -key {name}.key -subj '{subj}' -out {name}.csr")
    mkca(name)
    eff = "default" if issuer_kind == "ed25519" else md
    cnf = conf_for(issuer, eff)
    sh(f"openssl ca -batch -config {cnf} -cert {issuer}.crt -keyfile {issuer}.key -in {name}.csr -out {name}.crt -notext -startdate {start} -enddate {end} -extfile ext.cnf -extensions {section} -md {eff} {extra}")


def pem(name):
    return open(f"{W}/{name}.crt").read()


def keypem(name):
    # PKCS#8 private key
    return sh(f"openssl pkcs8 -topk8 -nocrypt -in {name}.key")


def der_b64(name):
    return sh(f"openssl x509 -in {name}.crt -outform DER | base64 -w0").strip()


fx = {}


def keep(label, name):
    fx[label] = pem(name)


write_ext("", 2)
# ---- RSA chain: root (pathlen 2) -> intermediate (pathlen 0) -> leaf
write_ext(", pathlen:2")
selfsigned("rsa_root", "rsa2048", "/CN=Test RSA Root CA/O=Example Test/C=US", "root_ca")
write_ext("", 0)
issue("rsa_inter", "rsa2048", "/CN=Test RSA Intermediate CA/O=Example Test/C=US", "rsa_root", "inter_ca", issuer_kind="rsa2048")
issue("rsa_leaf", "rsa2048", "/CN=example.test/O=Example Test/C=US", "rsa_inter", "leaf_server")
keep("rsa_root", "rsa_root"); keep("rsa_inter", "rsa_inter"); keep("rsa_leaf", "rsa_leaf")
fx["rsa_leaf_key"] = keypem("rsa_leaf")
fx["rsa_root_key"] = keypem("rsa_root")

# ---- EC chain: P-384 root -> P-256 intermediate -> P-256 leaf (ecdsa-with-SHA384 / SHA256)
write_ext("", 1)
selfsigned("ec_root", "p384", "/CN=Test EC Root CA/O=Example Test/C=US", "root_ca", md="sha384")
issue("ec_inter", "p256", "/CN=Test EC Intermediate CA/O=Example Test/C=US", "ec_root", "inter_ca", md="sha384")
issue("ec_leaf", "p256", "/CN=example.test/O=Example Test/C=US", "ec_inter", "leaf_server", md="sha256")
keep("ec_root", "ec_root"); keep("ec_inter", "ec_inter"); keep("ec_leaf", "ec_leaf")
fx["ec_leaf_key"] = keypem("ec_leaf")

# ---- Ed25519 root and leaf
selfsigned("ed_root", "ed25519", "/CN=Test Ed25519 Root CA/O=Example Test/C=US", "root_ca")
issue("ed_leaf", "ed25519", "/CN=ed.example.test", "ed_root", "ed_leaf", issuer_kind="ed25519")
keep("ed_root", "ed_root"); keep("ed_leaf", "ed_leaf")

# ---- the broken ones, all issued by the RSA intermediate unless said
issue("expired_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_plain", start="20200101000000Z", end="20210101000000Z")
issue("future_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_plain", start="20400101000000Z", end="20410101000000Z")
issue("clientonly_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_client_only")
issue("nosign_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_no_sign")
issue("critical_unknown_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_critical_unknown")
issue("cn_only_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_cn_only")
issue("wild_bad_leaf", "p256", "/CN=wild", "rsa_inter", "leaf_wild_bad")
issue("sha1_leaf", "p256", "/CN=example.test", "rsa_inter", "leaf_plain", md="sha1")
for n in ["expired_leaf", "future_leaf", "clientonly_leaf", "nosign_leaf", "critical_unknown_leaf", "cn_only_leaf", "wild_bad_leaf", "sha1_leaf"]:
    keep(n, n)

# ---- RSA-PSS signed leaf (SHA-256, salt 32) issued by the RSA root
write_ext("", 0)
keygen("pss_leaf", "p256")
sh("openssl req -new -key pss_leaf.key -subj '/CN=example.test' -out pss_leaf.csr")
cnf = conf_for("rsa_root", "sha256")
sh(f"openssl ca -batch -config {cnf} -cert rsa_root.crt -keyfile rsa_root.key -in pss_leaf.csr -out pss_leaf.crt -notext -startdate {START} -enddate {END} -extfile ext.cnf -extensions leaf_plain -md sha256 -sigopt rsa_padding_mode:pss -sigopt rsa_pss_saltlen:32")
keep("pss_leaf", "pss_leaf")

# ---- path length: root(pathlen 0 here) -> inter A -> inter B -> leaf
write_ext(", pathlen:0")
selfsigned("pl_root", "p256", "/CN=Pathlen Root/O=Example Test", "root_ca")
write_ext("", 5)
issue("pl_a", "p256", "/CN=Pathlen A", "pl_root", "inter_ca_nopath")
issue("pl_b", "p256", "/CN=Pathlen B", "pl_a", "inter_ca_nopath")
issue("pl_leaf", "p256", "/CN=example.test", "pl_b", "leaf_plain")
# root with pathlen 0 that is cut by an intermediate with pathlen 0 that has another intermediate below it
selfsigned("pl2_root", "p256", "/CN=Pathlen2 Root/O=Example Test", "root_ca")
write_ext("", 0)
issue("pl2_a", "p256", "/CN=Pathlen2 A", "pl2_root", "inter_ca")
issue("pl2_b", "p256", "/CN=Pathlen2 B", "pl2_a", "inter_ca_nopath")
issue("pl2_leaf", "p256", "/CN=example.test", "pl2_b", "leaf_plain")
for n in ["pl_root", "pl_a", "pl_b", "pl_leaf", "pl2_root", "pl2_a", "pl2_b", "pl2_leaf"]:
    keep(n, n)

# ---- name constraints: intermediate (permitted corp.test, 10/8; excluded secret.corp.test)
selfsigned("nc_root", "p256", "/CN=Constraint Root/O=Example Test", "root_ca")
write_ext("", 0)
issue("nc_inter", "p256", "/CN=Constraint Intermediate", "nc_root", "inter_ca_constrained")
issue("nc_ok_leaf", "p256", "/CN=host.corp.test", "nc_inter", "leaf_corp")
issue("nc_secret_leaf", "p256", "/CN=host.secret.corp.test", "nc_inter", "leaf_corp_secret")
issue("nc_outside_leaf", "p256", "/CN=host.other.test", "nc_inter", "leaf_outside")
issue("nc_ip_leaf", "p256", "/CN=host.corp.test", "nc_inter", "leaf_outside_ip")
for n in ["nc_root", "nc_inter", "nc_ok_leaf", "nc_secret_leaf", "nc_outside_leaf", "nc_ip_leaf"]:
    keep(n, n)

# ---- an intermediate that is not flagged as a CA, and one without keyCertSign, each signing a leaf
selfsigned("bad_root", "p256", "/CN=Bad Root/O=Example Test", "root_ca")
issue("notca_inter", "p256", "/CN=Not A CA", "bad_root", "ca_not_flagged")
issue("notca_leaf", "p256", "/CN=example.test", "notca_inter", "leaf_plain")
issue("nocertsign_inter", "p256", "/CN=No Cert Sign", "bad_root", "ca_no_certsign")
issue("nocertsign_leaf", "p256", "/CN=example.test", "nocertsign_inter", "leaf_plain")
for n in ["bad_root", "notca_inter", "notca_leaf", "nocertsign_inter", "nocertsign_leaf"]:
    keep(n, n)

# ---- a CSR made by openssl (with SAN), and a self-signed certificate with a subject of many kinds
keygen("csr_key", "p256")
open(W + "/csr.cnf", "w").write("""[req]
distinguished_name = dn
req_extensions = ext
prompt = no
[dn]
CN = csr.example.test
O = CSR Co
C = DE
[ext]
subjectAltName = DNS:csr.example.test, DNS:alt.example.test, IP:192.0.2.9
basicConstraints = CA:FALSE
""")
sh("openssl req -new -key csr_key.key -config csr.cnf -out csr.pem")
fx["csr"] = open(W + "/csr.pem").read()
fx["csr_key"] = keypem("csr_key")

# a certificate with a name of many kinds (UTF8, multi-valued RDN, escapes)
keygen("odd", "p256")
sh(r"""openssl req -x509 -new -key odd.key -days 7000 -out odd.crt -subj '/CN=Example\, "Odd" \+ Name/O=Café Co/OU=Dev\+Ops/C=FR/emailAddress=a@b.example' -utf8""")
keep("odd", "odd")

# the text form of a certificate as openssl prints it (text before the PEM block)
fx["rsa_leaf_text"] = sh("openssl x509 -in rsa_leaf.crt -text")

# a tampered copy of the RSA leaf: last byte of the signature flipped
import base64
der = base64.b64decode(der_b64("rsa_leaf"))
bad = bytearray(der)
bad[-1] ^= 1
fx["rsa_leaf_badsig"] = "-----BEGIN CERTIFICATE-----\n" + "\n".join(textwrap.wrap(base64.b64encode(bytes(bad)).decode(), 64)) + "\n-----END CERTIFICATE-----\n"
# and a copy where the subject CN inside the signed part is changed (same length): signature no longer matches
idx = der.find(b"example.test")
bad = bytearray(der)
bad[idx] = ord("E")
fx["rsa_leaf_edited"] = "-----BEGIN CERTIFICATE-----\n" + "\n".join(textwrap.wrap(base64.b64encode(bytes(bad)).decode(), 64)) + "\n-----END CERTIFICATE-----\n"

# keys for signing tests: P-256, RSA 2048, Ed25519
fx["ec_leaf_pub"] = sh("openssl pkey -in ec_leaf.key -pubout")
fx["rsa_leaf_pub"] = sh("openssl pkey -in rsa_leaf.key -pubout")

# values openssl computes for the RSA leaf, which tests compare with
fx_info = {
    "rsa_leaf_sha256": sh("openssl x509 -in rsa_leaf.crt -noout -fingerprint -sha256").strip().split("=")[1].replace(":", "").lower(),
    "rsa_leaf_serial": sh("openssl x509 -in rsa_leaf.crt -noout -serial").strip().split("=")[1].lower(),
    "rsa_leaf_subject": sh("openssl x509 -in rsa_leaf.crt -noout -subject -nameopt RFC2253").strip().split("=", 1)[1].strip(),
    "rsa_leaf_issuer": sh("openssl x509 -in rsa_leaf.crt -noout -issuer -nameopt RFC2253").strip().split("=", 1)[1].strip(),
}

lines = ["mod suite.library.pki.fixtures;", "",
         "/** Certificates, keys and requests made with OpenSSL for the std.pki tests (see tests/suite/library/pki/gen_fixtures.py). Valid from 2025-01-01 to 2045-01-01 unless the name says otherwise. */",
         "class pki_fixtures {"]


def lit(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("$", "$$")


for k in sorted(fx):
    lines.append(f'    static const {k} : string = "{lit(fx[k])}";')
for k in sorted(fx_info):
    lines.append(f'    static const {k} : string = "{lit(fx_info[k])}";')
lines.append("}")
open(OUT, "w", newline="\n").write("\n".join(lines) + "\n")
print("ok", len(fx), "fixtures")
