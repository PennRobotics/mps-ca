#!/bin/bash
/tmp/ba.sh "$@" | awk '
/^====/ {print; next}
{ a=substr($1,1,4); line=$0; sub(/^[0-9a-f]+: +/,"",line); gsub(/ +/," ",line);
  if (buf=="") first=a;
  buf = buf (buf==""?"":" | ") line;
  if (line ~ /call|ret|jmp|^j|^loop/) { printf "%s: %s\n", first, buf; buf="" } }
END { if (buf!="") printf "%s: %s\n", first, buf }'
