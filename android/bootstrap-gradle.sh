#!/usr/bin/env bash
# One-time setup on Arch: obtain a checksum-pinned Gradle distribution and generate the standard wrapper.
set -euo pipefail
cd -- "$(dirname -- "$0")"
version=8.11.1
sha=f397b287023acdba1e9f6fc5ea72d22dd63669d59ed4a289a29b1a76eee151c6
if [[ -f gradle/wrapper/gradle-wrapper.jar && -f gradlew ]]; then
    echo 'Standard Gradle wrapper already exists.'; exit 0
fi
for cmd in curl unzip sha256sum java; do command -v "$cmd" >/dev/null || { echo "Missing $cmd" >&2; exit 1; }; done
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
curl --fail --location --retry 2 --output "$work/gradle.zip" "https://services.gradle.org/distributions/gradle-$version-bin.zip"
printf '%s  %s\n' "$sha" "$work/gradle.zip" | sha256sum --check
unzip -q "$work/gradle.zip" -d "$work"
# Generate wrapper in an empty build so Android SDK is not needed at this point.
mkdir "$work/wrapper-project"
printf 'rootProject.name = "wrapper-bootstrap"\n' > "$work/wrapper-project/settings.gradle"
"$work/gradle-$version/bin/gradle" -p "$work/wrapper-project" --no-daemon wrapper --gradle-version "$version" --distribution-type bin --gradle-distribution-sha256-sum "$sha"
cp "$work/wrapper-project/gradlew" "$work/wrapper-project/gradlew.bat" .
cp "$work/wrapper-project/gradle/wrapper/gradle-wrapper.jar" gradle/wrapper/
chmod +x gradlew
printf '\nWrapper ready. Open this directory in Android Studio.\n'
