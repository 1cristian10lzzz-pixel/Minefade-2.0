#!/usr/bin/env python3
"""Repository-level checks for the Minefade 1.x Android build and release workflow."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = (ROOT / ".github/workflows/android-apk.yml").read_text(encoding="utf-8")
GRADLE = (ROOT / "app/build.gradle.kts").read_text(encoding="utf-8")
BUILD_DOC = (ROOT / "docs/ANDROID_BUILD_AND_RELEASE.md").read_text(encoding="utf-8")


def test_pull_requests_build_and_generated_assets_are_verified():
    assert "pull_request:" in WORKFLOW
    # The workflow may target release/work branches as well as main. Assert
    # that main remains enabled without forbidding those additional targets.
    assert re.search(r"(?m)^\s*branches:\s*\[main(?:,|\])", WORKFLOW)
    assert "Regenerate and verify deterministic assets" in WORKFLOW
    assert "diff -u \"$RUNNER_TEMP/generated-assets-first.sha256\" \"$RUNNER_TEMP/generated-assets-second.sha256\"" in WORKFLOW
    assert "git diff --cached --quiet" in WORKFLOW
    assert "git push origin HEAD:main" not in WORKFLOW
    assert "contents: read" in WORKFLOW


def test_write_permission_is_isolated_to_signed_release_job():
    assert "draft-release:" in WORKFLOW
    release_job = WORKFLOW[WORKFLOW.index("  draft-release:"):]
    assert "if: startsWith(github.ref, 'refs/heads/release/')" in release_job
    assert "contents: write" in release_job
    build_job = WORKFLOW[WORKFLOW.index("  build-and-test:"):WORKFLOW.index("  draft-release:")]
    assert "contents: write" not in build_job


def test_release_uses_persistent_signing_key_and_production_apk():
    assert 'signingConfig = signingConfigs.getByName("release")' in GRADLE
    assert "MINEFADE_RELEASE_KEYSTORE_PATH" in GRADLE
    assert "assembleRelease" in WORKFLOW
    assert "MINEFADE_RELEASE_KEYSTORE_BASE64" in WORKFLOW
    assert "MINEFADE_RELEASE_KEY_ALIAS" in WORKFLOW
    assert "storeType = \"JKS\"" in GRADLE
    assert "keytool -list -storetype JKS" in WORKFLOW
    assert "The release Base64 secret does not decode" in WORKFLOW
    assert "application-debuggable" in WORKFLOW
    assert "refs/heads/release/" in WORKFLOW
    assert "Upload signed Release APK artifact only" in WORKFLOW


def test_android_version_and_release_documentation_match():
    assert "versionCode = 54" in GRADLE
    assert 'val minefadeVersionName = "1.1.5"' in GRADLE
    assert "versionName = minefadeVersionName" in GRADLE
    assert "-DMINEFADE_ENGINE_VERSION=${minefadeVersionName}" in GRADLE
    assert "versionCode = 53" in BUILD_DOC
    assert "versionCode = 54" in BUILD_DOC
    assert "versionName = 1.1.5" in BUILD_DOC
    assert "versionCode='54'" in WORKFLOW
    assert "versionName='1.1.5'" in WORKFLOW


def test_release_artifact_contains_apk_and_zip_package_with_symbols_separate():
    apk_upload = WORKFLOW.split(
        "- name: Upload signed Release APK artifact only", 1
    )[1].split("- name: Upload native debug symbols separately", 1)[0]
    symbols_upload = WORKFLOW.split(
        "- name: Upload native debug symbols separately", 1
    )[1].split("- name: Upload validated installable APK", 1)[0]
    emulator_step = WORKFLOW.index(
        "- name: Install and launch Minefade in Android emulator"
    )
    apk_step = WORKFLOW.index("- name: Upload signed Release APK artifact only")
    draft = WORKFLOW.split("  draft-release:", 1)[1]

    assert apk_step > emulator_step
    assert "if: success() && startsWith(github.ref, 'refs/heads/release/')" in apk_upload
    assert "dist/Minefade-1.1.5-release.apk" in apk_upload
    assert "dist/Minefade-1.1.5-RELEASE-APK.zip" in apk_upload
    assert "dist/PACKAGE-SHA256.txt" in apk_upload
    assert "path: dist/*" not in apk_upload
    assert "Minefade-1.1.5-NATIVE-SYMBOLS" in symbols_upload
    assert "path: app/build/outputs/native-debug-symbols/release/native-debug-symbols.zip" in symbols_upload
    assert "files: |\n            dist/Minefade-1.1.5-release.apk\n            dist/Minefade-1.1.5-RELEASE-APK.zip\n            dist/PACKAGE-SHA256.txt" in draft
    assert "SHA256SUMS.txt" not in draft
    assert "signature-verification.txt" not in draft

def test_apk_zip_candidate_is_uploaded_before_emulator_smoke():
    package_step = WORKFLOW.index("- name: Package APK and verification evidence into ZIP")
    candidate_step = WORKFLOW.index("- name: Upload APK ZIP candidate before emulator validation")
    emulator_step = WORKFLOW.index("- name: Install and launch Minefade in Android emulator")
    assert package_step < candidate_step < emulator_step
    assert "unzip -t" in WORKFLOW
    assert "Minefade-1.1.5-APK-ZIP-CANDIDATE" in WORKFLOW
    assert "Minefade-1.1.5-VALIDATION-APK.zip" in WORKFLOW
    assert "Minefade-1.1.5-RELEASE-APK.zip" in WORKFLOW


if __name__ == "__main__":
    import pytest
    raise SystemExit(pytest.main([__file__, "-q"]))
