"""Build a self-contained UI and sign the application for ESP-IDF OTA."""
import gzip
import os
from pathlib import Path
import subprocess

Import("env")

root = Path(env["PROJECT_DIR"])
web = root / "web"
if (web / "index.html").exists():
    page = (web / "index.html").read_text(encoding="utf-8")
    for name in ("style.css", "icon.svg", "colors.js", "noble.js", "backup.js", "app.js"):
        page = page.replace("{{" + name + "}}", (web / name).read_text(encoding="utf-8"))
    data = gzip.compress(page.encode("utf-8"), compresslevel=9, mtime=0)
    header = root / ".pio" / "ui.inc"
    header.parent.mkdir(exist_ok=True)
    contents = "\n".join(",".join(map(str, data[i:i+32])) + "," for i in range(0, len(data), 32))
    if not header.exists() or header.read_text(encoding="utf-8") != contents:
        header.write_text(contents, encoding="utf-8")

def sign(source, target, env):
    image = Path(str(target[0]))
    tool = Path(env.PioPlatform().get_package_dir("tool-esptoolpy")) / "espsecure.py"
    def espsecure(*args):
        subprocess.run([env.subst("$PYTHONEXE"), str(tool), *args], check=True)

    custom = os.getenv("PANDALED_SIGNING_KEY")
    home = Path(os.getenv("LOCALAPPDATA", Path.home() / ".local" / "share"))
    key = Path(custom) if custom else home / "PandaLED" / "keys" / "ota-v15.pem"
    if not custom and not key.exists():
        key.parent.mkdir(parents=True, mode=0o700, exist_ok=True)
        espsecure("generate_signing_key", "--version", "2", str(key))
        if os.name != "nt":
            key.chmod(0o600)
        print("Keep this private OTA key for future builds:", key)
    if not key.is_file():
        raise FileNotFoundError("PANDALED_SIGNING_KEY is missing")
    signed = image.with_suffix(".signed.bin")
    espsecure("sign_data", "--version", "2", "--keyfile", str(key),
              "--output", str(signed), str(image))
    espsecure("verify_signature", "--version", "2", "--keyfile", str(key), str(signed))
    if signed.stat().st_size > 0x2F0000:
        raise ValueError("Signed image does not fit an OTA slot")
    signed.replace(image)

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", sign)
