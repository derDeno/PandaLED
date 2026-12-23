"""Check the single PandaLED image after the build has verified signatures."""
import gzip
from pathlib import Path

root = Path(__file__).resolve().parents[1]
web = root / "web"
page = (web / "index.html").read_text(encoding="utf-8")
for name in ("style.css", "icon.svg", "colors.js", "noble.js", "backup.js", "app.js"):
    page = page.replace("{{" + name + "}}", (web / name).read_text(encoding="utf-8"))
packed = (root / ".pio" / "ui.inc").read_text(encoding="utf-8")
payload = bytes(int(value) for value in packed.split(",") if value.strip())
assert gzip.decompress(payload).decode("utf-8") == page
build = root / ".pio" / "build"
project = b"pandaled_v15"
folder = build / "pandaled-v1_5"
app = (folder / "firmware.bin").read_bytes()
assert app[0] == 0xE9 and app[80:112].rstrip(b"\0") == project
assert len(app) <= 0x2F0000 and len(app) % 4096 == 0
assert app[-4096:-4094] == b"\xe7\x02", "Missing RSA signature block"
assert payload in app, "Bundled page does not match web/"
for subdir in ("", "bootloader"):
    config = (folder / subdir / "config" / "sdkconfig.h").read_text(encoding="utf-8")
    assert "#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1" in config
    assert "#define CONFIG_SECURE_SIGNED_ON_UPDATE 1" in config
    assert "#define CONFIG_SECURE_BOOT 1" not in config
print(project.decode(), len(app), "bytes including", len(payload), "bytes of WebUI")
print("PASS: matching UI, unified OTA target and rollback settings")
