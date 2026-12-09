#!/bin/sh
# NAVIGUE.XOA's tests (tests/test_navigue.py): two test authorities and three test sites, made once
# with OpenSSL (Git for Windows' own) and kept here. Test keys only: they guard nothing.
set -e
export MSYS_NO_PATHCONV=1          # Git Bash would take "/CN=..." for a path.
openssl req -x509 -newkey rsa:2048 -nodes -keyout ca.key -out ca.pem -days 3650 -subj "/CN=XenonOS Test CA" \
  -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
openssl req -x509 -newkey rsa:2048 -nodes -keyout autre-ca.key -out autre-ca.pem -days 3650 -subj "/CN=Not Trusted CA" \
  -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
site() {   # name, key kind, authority
  if [ "$2" = ec ]; then openssl ecparam -name prime256v1 -genkey -noout -out $1.key; else openssl genrsa -out $1.key 2048 2>/dev/null; fi
  openssl req -new -key $1.key -out $1.csr -subj "/CN=$1.test" 2>/dev/null
  printf "subjectAltName=DNS:$1.test\nbasicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\n" > $1.ext
  openssl x509 -req -in $1.csr -CA $3.pem -CAkey $3.key -CAcreateserial -out $1.pem -days 3000 -extfile $1.ext 2>/dev/null
  rm -f $1.csr $1.ext
}
site site rsa ca
site courbe ec ca
site inconnu rsa autre-ca
rm -f ca.key autre-ca.key *.srl
