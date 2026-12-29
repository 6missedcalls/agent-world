"""Build a disposable feed with the pinned SDK. Never access the owner's Keychain."""
import base64
from pathlib import Path
import secrets
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "script"))
import release_mac as mac


def verify(app, tools, work):
    # Only this random in-memory seed is passed to SDK test tools over stdin.
    seed = secrets.token_bytes(32)
    public = subprocess.check_output([mac.XCRUN, "swift", "-e", """
import CryptoKit
import Foundation
let seed = FileHandle.standardInput.readDataToEndOfFile()
let key = try Curve25519.Signing.PrivateKey(rawRepresentation: seed)
print(key.publicKey.rawRepresentation.base64EncodedString())
"""], input=seed, text=False).decode().strip()
    version = mac.dist.release.project_version()
    image = work / "image"
    image.mkdir()
    copy = image / mac.dist.APP
    run = mac.dist.run
    run("/usr/bin/ditto", app, copy)
    run("/usr/bin/plutil", "-replace", "SUPublicEDKey", "-string", public, copy / "Contents/Info.plist")
    run(mac.CODESIGN, "--force", "--sign", "-", copy)
    mac.check_app(copy, version, public)
    feed = work / "feed"
    feed.mkdir()
    mac.dist.make_dmg(image, feed)
    run(tools / "generate_appcast", "--ed-key-file", "-", "--maximum-deltas", "0",
        "--download-url-prefix", f"{mac.dist.REPO}/releases/download/v{version}/", feed,
        input=base64.b64encode(seed))
    mac.verify_signatures(feed, version, public)
    for name in ("appcast.xml", mac.dist.DMG):
        file = feed / name
        data = file.read_bytes()
        if name == mac.dist.DMG:
            file.write_bytes(data[:-1] + bytes([data[-1] ^ 1]))
        else:
            file.write_bytes(data.replace(b"Agent World", b"Agent WorLd", 1))
        try:
            mac.verify_signatures(feed, version, public)
        except subprocess.CalledProcessError:
            pass
        else:
            raise AssertionError("Accepted a modified " + name)
        file.write_bytes(data)

    # Round-trip the production ZIP layout through the actual installer. Only
    # Developer ID policy is unavailable to this ad hoc, isolated build.
    stage = work / "agent-world"
    image.rename(stage)
    (stage / "VERSION").write_text(version + "\n")
    run("/usr/bin/zip", "-q", "-X", "-y", "-D", "-r", "mac.zip", stage.name, cwd=work)
    script = mac.dist.ROOT / "script/quick-install.sh"
    installer = {"__name__": "quick_install"}
    exec(script.read_text().split("<<'PY'\n", 1)[1].rsplit("\nPY", 1)[0], installer)
    with patch.object(subprocess, "run"):
        installer["unpack"](work / "mac.zip", work / "installed", version, "macos-universal")
    mac.check_app(work / "installed" / mac.dist.APP, version, public)

    def sign(manifest):
        signature = subprocess.check_output(
            [tools / "sign_update", "--ed-key-file", "-", "-p", manifest], input=base64.b64encode(seed))
        manifest.with_suffix(".sig").write_bytes(signature)

    return public, sign


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        verify(Path(sys.argv[1]), Path(sys.argv[2]), Path(folder))
