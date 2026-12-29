"""Owner-only Mac build. Keep both identities in the login Keychain. Never publish."""
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
import distribute as dist

ACCOUNT = "local.agent-world.viewer.sparkle"
PROFILE = "agent-world-notary"
BUNDLE = "local.agent-world.viewer"
FEED = dist.REPO + "/releases/latest/download/appcast.xml"
NS = "{http://www.andymatuschak.org/xml-namespaces/sparkle}"
CODESIGN = "/usr/bin/codesign"
XCRUN = "/usr/bin/xcrun"


def output(*args):
    return subprocess.check_output(args, cwd=dist.ROOT, text=True).strip()


def check_owner(commit, identity):
    if sys.platform != "darwin" or any(key in os.environ for key in ("CI", "GITHUB_ACTIONS", "RUNNER_ENVIRONMENT")):
        raise ValueError("Run on the release owner's Mac outside CI")
    if (not re.fullmatch("[0-9a-f]{40}", commit) or output("git", "rev-parse", "HEAD") != commit
            or output("git", "status", "--porcelain", "--untracked-files=all")):
        raise ValueError("Use a clean checkout of the exact reviewed commit")
    if not re.fullmatch("[A-F0-9]{40}", identity) or not re.search(
            rf'\b{identity} "Developer ID Application: ', output("/usr/bin/security", "find-identity", "-v", "-p", "codesigning")):
        raise ValueError("Expected the fingerprint of a valid Developer ID Application identity")


def check_app(app, version, public_key):
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    required = dict(CFBundleIdentifier=BUNDLE, CFBundleShortVersionString=version, CFBundleVersion=version,
                    CFBundleExecutable="Agent World", CFBundlePackageType="APPL", SUFeedURL=FEED,
                    SUPublicEDKey=public_key, SURequireSignedFeed=True, SURequireFeedBundleIdentifier=True,
                    SUVerifyUpdateBeforeExtraction=True, SUAllowsAutomaticUpdates=False, SUAutomaticallyUpdate=False,
                    SUEnableAutomaticChecks=False, SUScheduledCheckInterval=86400,
                    SUAllowsPackageUpdates=False, SUAllowsKeyRotationBeforeExtraction=False)
    if not re.fullmatch("[A-Za-z0-9+/]{43}=", public_key) or any(info.get(k) != v for k, v in required.items()):
        raise ValueError("Wrong app, version, update policy or Keychain identity")
    for item in ("MacOS/Agent World", "Helpers/agent-world", "Helpers/agent-world-runner",
                 "Frameworks/Sparkle.framework/Versions/B/Sparkle"):
        binary = app / "Contents" / item
        if not binary.is_file() or binary.is_symlink():
            raise ValueError("Missing embedded binary " + item)
        if set(output("/usr/bin/lipo", "-archs", binary).split()) != {"arm64", "x86_64"}:
            raise ValueError("Expected a universal binary " + item)
    dist.run(CODESIGN, "--verify", "--deep", "--strict", app)


def sign_app(app, identity, work):
    sign = (CODESIGN, "--force", "--timestamp", "--options", "runtime", "--sign", identity)
    contents = app / "Contents"
    framework = contents / "Frameworks/Sparkle.framework"
    for child in ("XPCServices/Installer.xpc", "XPCServices/Downloader.xpc", "Updater.app", "Autoupdate"):
        dist.run(*sign, framework / "Versions/B" / child)
    dist.run(*sign, framework)
    for helper in ("agent-world", "agent-world-runner"):
        dist.run(*sign, contents / "Helpers" / helper)
    audio = work / "audio.plist"
    audio.write_bytes(plistlib.dumps({"com.apple.security.device.audio-input": True}))
    dist.run(*sign, "--entitlements", audio, app)
    dist.run(CODESIGN, "--verify", "--deep", "--strict", app)


def verify_feed(folder, version):
    feed = folder / "appcast.xml"
    data = feed.read_bytes()
    root = ET.fromstring(data)
    items = root.findall("channel/item")
    if (len(items) != 1 or root.findtext("channel/" + NS + "bundleIdentifier") != BUNDLE
            or items[0].findtext(NS + "version") != version
            or items[0].findtext(NS + "shortVersionString") != version
            or len(items[0].findall("enclosure")) != 1 or b"<!-- sparkle-signatures:" not in data):
        raise ValueError("Missing signed single-version Agent World appcast")
    enclosure = items[0].find("enclosure")
    signature = enclosure.get(NS + "edSignature", "")
    if (enclosure.get("url") != f"{dist.REPO}/releases/download/v{version}/{dist.DMG}"
            or enclosure.get("length") != str((folder / dist.DMG).stat().st_size)
            or not re.fullmatch("[A-Za-z0-9+/]{86}==", signature)):
        raise ValueError("Unexpected Sparkle enclosure")
    return signature


def verify_signatures(folder, version, key):
    image_signature = verify_feed(folder, version)
    feed = folder / "appcast.xml"
    # Sparkle 2.11.1 appends the signed byte count and signature in an XML comment.
    trailer = re.search(rb'<!-- sparkle-signatures:\nedSignature: ([A-Za-z0-9+/]{86}==)\nlength: ([0-9]+)\n-->\n?\Z',
                        feed.read_bytes())
    if not trailer or trailer.start() != int(trailer[2]):
        raise ValueError("Invalid appcast signature trailer")
    dist.run(XCRUN, "swift", dist.ROOT / "script/verify_mac.swift", key, trailer[1].decode(),
             trailer[2].decode(), image_signature, feed, folder / dist.DMG)


def public_key():
    # Resolve the public key from reviewed source, never from a downloaded artifact.
    config = (dist.ROOT / "cmake/Sparkle.cmake").read_text()
    key, = re.findall(r'<key>SUPublicEDKey</key><string>([^<]+)</string>', config)
    return key


def verify_staged(app, folder, version):
    key = public_key()
    check_app(app, version, key)
    verify_signatures(folder, version, key)


def notarize(submission, target):
    ticket = json.loads(output(XCRUN, "notarytool", "submit", submission, "--keychain-profile", PROFILE,
                               "--wait", "--output-format", "json"))
    if ticket.get("status") != "Accepted":
        raise ValueError(f"Apple did not accept {target.name}. See notarytool log for {ticket.get('id')}.")
    dist.run(XCRUN, "stapler", "staple", target)
    dist.run(XCRUN, "stapler", "validate", target)
    dist.run(CODESIGN, "--verify", "--strict", target)


def notarize_and_feed(stage, work, tools, identity, version):
    app = stage / dist.APP
    # Homebrew copies the app out of the image. Include its offline ticket
    # before sealing the image, then notarize the final container separately.
    upload = work / "notarization.zip"
    dist.run("/usr/bin/ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", app, upload)
    notarize(upload, app)
    dist.run("/usr/sbin/spctl", "--assess", "--type", "execute", app)
    folder = work / "signed"
    folder.mkdir()
    dmg = folder / dist.DMG
    dist.make_dmg(stage, folder, require_ticket=True)
    dist.run(CODESIGN, "--force", "--timestamp", "--sign", identity, dmg)
    notarize(dmg, dmg)
    dist.run("/usr/sbin/spctl", "--assess", "--type", "open", "--context", "context:primary-signature", dmg)
    # Sign the final stapled image. Never change it after generating the feed.
    dist.run(tools / "generate_appcast", "--account", ACCOUNT, "--maximum-deltas", "0",
             "--download-url-prefix", f"{dist.REPO}/releases/download/v{version}/", folder)
    verify_signatures(folder, version, public_key())
    return folder


def build(work, commit):
    source, build, stage = work / "source", work / "build", work / "agent-world"
    source.mkdir()
    archive = work / "source.tar"
    dist.run("git", "archive", "--format=tar", "-o", archive, commit, cwd=dist.ROOT)
    dist.run("/usr/bin/tar", "-xf", archive, "-C", source)
    # The archived source may be unpacked far from the owner's checkout.
    for name, data in dist.desktop_assets.resolve().items():
        path = work / "resources" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    dist.desktop_assets.pack(work / "resources", work / dist.desktop_assets.NAME)
    dist.run("cmake", "-S", source, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
             "-DAGENT_WORLD_BUILD_WINDOW=ON", "-DAGENT_WORLD_SPARKLE=ON", "-DBUILD_TESTING=ON",
             "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=13.0")
    dist.run("cmake", "--build", build, "--parallel", "4")
    dist.run("ctest", "--test-dir", build, "--no-tests=error", "--output-on-failure", "--output-junit", "tests.xml")
    dist.run(sys.executable, "-IB", source / "script/verify_before_release.py", "--check-report", build / "tests.xml")
    dist.run("cmake", "--install", build, "--component", "game", "--prefix", stage)
    dist.run(sys.executable, "-IB", source / "tests/test_install.py", stage, build / "desktop-assets")
    return stage, build / "sparkle-sdk/bin"


def identity(selected=None):
    listing = output("/usr/bin/security", "find-identity", "-v", "-p", "codesigning")
    matches = re.findall(r'\b([A-F0-9]{40}) "Developer ID Application: ', listing)
    if not matches:
        raise ValueError("No valid Developer ID Application identity. In Xcode, open Settings → Accounts → "
                         "Manage Certificates. Import the existing identity with its private key or create one.")
    # Never silently select a certificate from a different project or team.
    if selected is None:
        configured = subprocess.run(["git", "config", "--local", "--get", "agentworld.signingIdentity"],
                                    cwd=dist.ROOT, capture_output=True, text=True, check=False)
        if configured.returncode or not configured.stdout.strip():
            raise ValueError("Choose the Agent World identity once with "
                             "git config --local agentworld.signingIdentity FINGERPRINT")
        selected = configured.stdout.strip()
    if selected not in matches:
        raise ValueError("The selected Agent World Developer ID Application identity is unavailable.")
    return selected


def signing_preflight(commit, selected=None):
    signer = identity(selected)
    check_owner(commit, signer)
    try:
        # Do not print submission history, account details or stored credentials.
        dist.run(XCRUN, "notarytool", "history", "--keychain-profile", PROFILE,
                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    except subprocess.SubprocessError as exc:
        raise ValueError(f"Check your connection and Apple credentials. To configure the profile run "
                         f"xcrun notarytool store-credentials {PROFILE}") from exc
    return signer


def check_zip_install(archive, work, version):
    home = work / "installer-test"
    home.mkdir(mode=0o700)
    dist.run("/bin/sh", dist.ROOT / "script/quick-install.sh", "--version", version,
             "--archive", archive, "--sha256", hashlib.sha256(archive.read_bytes()).hexdigest(),
             env={**os.environ, "HOME": str(home)})
    dist.run(XCRUN, "stapler", "validate", home / "Applications/Agent World" / version / dist.APP)


def package(stage, tools, work, version, commit, signer, destination):
    check_owner(commit, signer)
    key = output(tools / "generate_keys", "--account", ACCOUNT, "-p")
    if key != public_key():
        raise ValueError("The Sparkle Keychain account does not match the embedded public key.")
    app = stage / dist.APP
    check_app(app, version, key)
    sign_app(app, signer, work)
    signed = notarize_and_feed(stage, work, tools, signer, version)
    verify_staged(app, signed, version)
    (stage / "VERSION").write_text(version + "\n")
    archive = destination / f"agent-world-{version}-macos-universal.zip"
    dist.run("/usr/bin/zip", "-q", "-X", "-y", "-D", "-r", archive, stage.name, cwd=work)
    check_zip_install(archive, work, version)
    for name in (dist.DMG, "appcast.xml"):
        (destination / name).write_bytes((signed / name).read_bytes())


if __name__ == "__main__":
    if len(sys.argv) != 5 or sys.argv[1] != "--verify":
        sys.exit("Use ./release X.Y.Z on the owner Mac.")
    verify_staged(Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4])
