#!/usr/bin/env bash
set -euo pipefail
jar=$(realpath "${1:?Supply the official server jar for Java Edition 26.4.1}")
cd "$(dirname "$0")"
echo "20079a472e74225dc17f924ae69eb7710b372f58  $jar" | sha1sum -c -
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
unzip -q "$jar" 'META-INF/versions/*' 'META-INF/libraries/*' -d "$tmp"
export CLASSPATH=$(find "$tmp/META-INF" -name "*.jar" | paste -sd:)
java -Xmx1300M -XX:ActiveProcessorCount=3 net.minecraft.gametest.Main --packs packs --tests check:probe --universe "$tmp/world" --report repeat.xml >repeat.log 2>&1
grep 'All 1 required tests passed' repeat.log
