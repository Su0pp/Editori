#!/bin/sh
# Generates stress files for manual checks: a 200k-char single line and a 100k-line C++ file.
out=${1:-/tmp/editori-samples}
mkdir -p "$out"
python3 -c "print('var a=' + ','.join(str(i) for i in range(40000)) + ';')" > "$out/longline.js"
python3 -c "
for i in range(100000): print(f'int value{i} = {i}; // line {i}')" > "$out/big.cpp"
printf 'emoji: \xf0\x9f\x98\x80 caf\xc3\xa9\r\nsecond line\r\n' > "$out/crlf.txt"
head -c 3000 /dev/urandom > "$out/binary.bin"
echo "$out"
