#!/usr/bin/env python3
# Makes the token fixtures of tests/suite/library/pki with PyJWT and cryptography: keys as JWK, tokens of every algorithm, and
# attack tokens. Writes the .sharp file given as argv[1]. Run in WSL.
import base64, hashlib, hmac, json, sys
import jwt
from jwt.algorithms import RSAAlgorithm, ECAlgorithm, OKPAlgorithm
from cryptography.hazmat.primitives.asymmetric import rsa, ec, ed25519
from cryptography.hazmat.primitives import serialization

OUT = sys.argv[1]
fx = {}


def b64(b):
    return base64.urlsafe_b64encode(b).rstrip(b"=").decode()


CLAIMS = {"iss": "https://issuer.test", "sub": "alice", "aud": ["api-one", "api-two"], "iat": 1700000000, "nbf": 1700000000,
          "exp": 1800000000, "jti": "abc-123", "role": "admin"}

# ---- HMAC
secret = bytes(range(1, 65))
fx["hs_secret"] = b64(secret)
fx["hs_jwk"] = json.dumps({"kty": "oct", "k": b64(secret), "kid": "hs1"})
for alg in ["HS256", "HS384", "HS512"]:
    fx["token_" + alg] = jwt.encode(CLAIMS, secret, algorithm=alg, headers={"kid": "hs1"})

# ---- RSA
rk = rsa.generate_private_key(public_exponent=65537, key_size=2048)
fx["rsa_jwk_private"] = RSAAlgorithm.to_jwk(rk)
pub = json.loads(RSAAlgorithm.to_jwk(rk.public_key()))
pub["kid"] = "rsa1"
fx["rsa_jwk_public"] = json.dumps(pub)
priv = json.loads(fx["rsa_jwk_private"])
priv["kid"] = "rsa1"
fx["rsa_jwk_private"] = json.dumps(priv)
rsa_pem = rk.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
fx["rsa_private_pem"] = rsa_pem.decode()
fx["rsa_public_pem"] = rk.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo).decode()
for alg in ["RS256", "RS384", "RS512", "PS256", "PS384", "PS512"]:
    fx["token_" + alg] = jwt.encode(CLAIMS, rsa_pem, algorithm=alg, headers={"kid": "rsa1"})
# a 1024 bit RSA key: refused by the 2048 bit rule
rk1 = rsa.generate_private_key(public_exponent=65537, key_size=1024)
small = json.loads(RSAAlgorithm.to_jwk(rk1.public_key()))
small["kid"] = "small"
fx["rsa1024_jwk_public"] = json.dumps(small)
fx["token_RS256_1024"] = jwt.encode(CLAIMS, rk1.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()), algorithm="RS256", headers={"kid": "small"})

# ---- EC
for name, curve, alg in [("ec256", ec.SECP256R1(), "ES256"), ("ec384", ec.SECP384R1(), "ES384"), ("ec521", ec.SECP521R1(), "ES512")]:
    k = ec.generate_private_key(curve)
    p = json.loads(ECAlgorithm.to_jwk(k))
    p["kid"] = name
    fx[name + "_jwk_private"] = json.dumps(p)
    q = json.loads(ECAlgorithm.to_jwk(k.public_key()))
    q["kid"] = name
    fx[name + "_jwk_public"] = json.dumps(q)
    pem = k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
    fx["token_" + alg] = jwt.encode(CLAIMS, pem, algorithm=alg, headers={"kid": name})

# ---- Ed25519
ek = ed25519.Ed25519PrivateKey.generate()
p = json.loads(OKPAlgorithm.to_jwk(ek))
p["kid"] = "ed1"
fx["ed_jwk_private"] = json.dumps(p)
q = json.loads(OKPAlgorithm.to_jwk(ek.public_key()))
q["kid"] = "ed1"
fx["ed_jwk_public"] = json.dumps(q)
fx["token_EdDSA"] = jwt.encode(CLAIMS, ek.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()), algorithm="EdDSA", headers={"kid": "ed1"})

# ---- the key set of the public keys (and a key we cannot read, and one for encryption)
keys = [json.loads(fx["rsa_jwk_public"]), json.loads(fx["ec256_jwk_public"]), json.loads(fx["ec384_jwk_public"]), json.loads(fx["ec521_jwk_public"]),
        json.loads(fx["ed_jwk_public"])]
fx["jwks_public"] = json.dumps({"keys": keys})
odd = {"kty": "EC", "crv": "secp256k1", "x": "AAAA", "y": "AAAA", "kid": "k1-curve"}
enc = dict(keys[1]); enc["use"] = "enc"; enc["kid"] = "enc-only"
fx["jwks_with_odd"] = json.dumps({"keys": [odd, {"kty": "FOO"}, keys[0], enc]})


# ---- attacks, written by hand
def manual(header, payload, key=None, raw_header=None, raw_payload=None):
    h = raw_header if raw_header is not None else json.dumps(header, separators=(",", ":")).encode()
    p = raw_payload if raw_payload is not None else json.dumps(payload, separators=(",", ":")).encode()
    signing = b64(h) + "." + b64(p)
    sig = b"" if key is None else hmac.new(key, signing.encode(), hashlib.sha256).digest()
    return signing + "." + b64(sig)


fx["attack_none"] = manual({"alg": "none", "typ": "JWT"}, CLAIMS)
fx["attack_None_case"] = manual({"alg": "None"}, CLAIMS)
fx["attack_NONE_withsig"] = manual({"alg": "NONE"}, CLAIMS, key=b"x" * 32)
# the classic confusion: an RS256 key set, a token that says HS256 and is signed with the PUBLIC key text (and its modulus) as the secret
fx["attack_hs_with_public_pem"] = manual({"alg": "HS256", "kid": "rsa1"}, CLAIMS, key=fx["rsa_public_pem"].encode())
n = base64.urlsafe_b64decode(json.loads(fx["rsa_jwk_public"])["n"] + "==")
fx["attack_hs_with_modulus"] = manual({"alg": "HS256", "kid": "rsa1"}, CLAIMS, key=n)
fx["attack_hs_with_der"] = manual({"alg": "HS256", "kid": "rsa1"}, CLAIMS, key=rk.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo))
# a token that says RS256 but is signed by an HMAC secret
fx["attack_rs_with_hmac"] = manual({"alg": "RS256", "kid": "rsa1"}, CLAIMS, key=secret)
# header tricks, signed with the good HMAC secret so only the header can be at fault
good = lambda h, p=CLAIMS: manual(h, p, key=secret)
fx["attack_kid_path"] = good({"alg": "HS256", "kid": "../../dev/null"})
fx["attack_kid_sql"] = good({"alg": "HS256", "kid": "x' OR '1'='1"})
fx["attack_kid_number"] = good({"alg": "HS256", "kid": 7})
fx["attack_jku"] = good({"alg": "HS256", "kid": "hs1", "jku": "https://evil.test/jwks.json", "jwk": json.loads(fx["rsa_jwk_public"]), "x5u": "https://evil.test/x.pem"})
fx["attack_crit"] = good({"alg": "HS256", "kid": "hs1", "crit": ["exp"]})
fx["attack_b64false"] = good({"alg": "HS256", "kid": "hs1", "b64": False, "crit": ["b64"]})
fx["attack_dup_header"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1","alg":"HS512"}', raw_payload=json.dumps(CLAIMS).encode())
fx["attack_dup_claim"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1"}', raw_payload=b'{"sub":"alice","exp":1800000000,"sub":"admin"}')
fx["attack_dup_claim_escaped"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1"}', raw_payload=b'{"sub":"alice","exp":1800000000,"\\u0073ub":"admin"}')
fx["attack_dup_nested"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1"}', raw_payload=b'{"exp":1800000000,"a":{"b":1,"b":2}}')
fx["attack_header_array"] = manual(None, None, key=secret, raw_header=b'["alg","HS256"]', raw_payload=json.dumps(CLAIMS).encode())
fx["attack_payload_array"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1"}', raw_payload=b'[1,2]')
fx["attack_payload_text"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1"}', raw_payload=b'"hello"')
fx["attack_alg_number"] = manual(None, None, key=secret, raw_header=b'{"alg":256,"kid":"hs1"}', raw_payload=json.dumps(CLAIMS).encode())
fx["attack_no_alg"] = manual(None, None, key=secret, raw_header=b'{"kid":"hs1"}', raw_payload=json.dumps(CLAIMS).encode())
fx["attack_exp_text"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, exp="1800000000"))
fx["attack_aud_number"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, aud=5))
fx["attack_aud_mixed"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, aud=["api-one", 5]))
fx["attack_not_utf8"] = manual(None, None, key=secret, raw_header=b'{"alg":"HS256","kid":"hs1"}', raw_payload=b'{"sub":"\xff\xfe","exp":1800000000}')
# claims variants (valid signatures)
fx["claims_expired"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, exp=1700000100))
fx["claims_nbf_future"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, nbf=1790000000))
fx["claims_iat_future"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, iat=1790000000, nbf=1700000000))
fx["claims_no_exp"] = good({"alg": "HS256", "kid": "hs1"}, {k: v for k, v in CLAIMS.items() if k != "exp"})
fx["claims_aud_text"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, aud="api-one"))
fx["claims_no_aud"] = good({"alg": "HS256", "kid": "hs1"}, {k: v for k, v in CLAIMS.items() if k != "aud"})
fx["claims_typ_at"] = good({"alg": "HS256", "kid": "hs1", "typ": "at+jwt"})
fx["claims_typ_jwt"] = good({"alg": "HS256", "kid": "hs1", "typ": "application/JWT"})
fx["claims_no_kid"] = good({"alg": "HS256"})
fx["claims_fraction_exp"] = good({"alg": "HS256", "kid": "hs1"}, dict(CLAIMS, exp=1750000000.5))

lines = ["mod suite.library.pki.jwt_fixtures;", "",
         "/** Keys (as JWK) and tokens made with PyJWT and cryptography for the std.pki token tests (see tests/suite/library/pki/gen_jwt_fixtures.py). The claims of the good tokens: iss https://issuer.test, sub alice, aud [api-one, api-two], iat and nbf 1700000000, exp 1800000000, jti abc-123, role admin. */",
         "class jwt_fixtures {"]


def lit(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("$", "$$")


for k in sorted(fx):
    lines.append(f'    static const {k} : string = "{lit(fx[k])}";')
lines.append("}")
open(OUT, "w", newline="\n").write("\n".join(lines) + "\n")
print("ok", len(fx))
