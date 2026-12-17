import hashlib
import os
import sys
import platform
import tempfile
import urllib.request
import zipfile
import shutil

ORGANIZATION = "moonlight-stream"
PREBUILT_REPO = "moonlight-qt-deps"
TAG = "v23"
ASSET_SHA256 = {
    "macOS-universal.zip": "cf11af2aecdd132cecdd00e195d67c90909be21512e2e2727dd8caf83ed436ef",
    "steamlink.zip": "76a2e07dc6a2679400f9d4040131a3511a5d136b9e62bb6b8a4232009b0f246e",
}

def get_platform_config():
    system = platform.system()
    if system == "Darwin":
        return "mac", "macOS-universal.zip"
    if system == "Linux":
        return "steamlink", "steamlink.zip"

    print(f"Error: Unsupported platform ({system})")
    sys.exit(1)

def download_and_extract():
    subfolder, asset_name = get_platform_config()
    
    target_dir = os.path.join(os.getcwd(), "libs", subfolder)
    url = f"https://github.com/{ORGANIZATION}/{PREBUILT_REPO}/releases/download/{TAG}/{asset_name}"

    os.makedirs(os.path.dirname(target_dir), exist_ok=True)
    with tempfile.TemporaryDirectory(dir=os.path.dirname(target_dir)) as staging:
        archive_path = os.path.join(staging, asset_name)
        print(f"Downloading {asset_name}...")
        urllib.request.urlretrieve(url, archive_path)

        digest = hashlib.sha256()
        with open(archive_path, "rb") as archive:
            for chunk in iter(lambda: archive.read(1024 * 1024), b""):
                digest.update(chunk)
        if digest.hexdigest() != ASSET_SHA256[asset_name]:
            sys.exit(f"SHA-256 verification failed for {asset_name}")

        extracted = os.path.join(staging, "extracted")
        print(f"Extracting {asset_name}...")
        with zipfile.ZipFile(archive_path, "r") as archive:
            archive.extractall(extracted)

        if os.path.exists(target_dir):
            shutil.rmtree(target_dir)
        os.replace(extracted, target_dir)
    print("Dependencies successfully deployed")

if __name__ == "__main__":
    download_and_extract()
