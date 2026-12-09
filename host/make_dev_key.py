"""Create a disposable P-256 demo signer and its NXP public-key header once."""
from pathlib import Path
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = Path(__file__).resolve().parent
private_path = ROOT / "developer_private_key.pem"
header_path = ROOT.parent / "nxp_firmware" / "developer_public_key.h"
if private_path.exists() or header_path.exists():
    raise SystemExit("Key already exists; refusing to replace it")

key = ec.generate_private_key(ec.SECP256R1())
numbers = key.public_key().public_numbers()
public = numbers.x.to_bytes(32, "big") + numbers.y.to_bytes(32, "big")
private_path.write_bytes(key.private_bytes(
    serialization.Encoding.PEM,
    serialization.PrivateFormat.PKCS8,
    serialization.NoEncryption(),
))
rows = ["    " + ", ".join(f"0x{x:02x}" for x in public[i:i+8]) + "," for i in range(0, 64, 8)]
header_path.write_text(
    "#ifndef DEVELOPER_PUBLIC_KEY_H\n#define DEVELOPER_PUBLIC_KEY_H\n"
    "#include <stdint.h>\n"
    "static const uint8_t developer_public_key[64] __attribute__((aligned(4))) = {\n"
    + "\n".join(rows) + "\n};\n#endif\n",
    encoding="ascii",
)
print("Created demo signer and NXP public-key header")
