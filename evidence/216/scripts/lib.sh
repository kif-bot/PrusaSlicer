# Helpers for the command files.
AUTH="Authorization: Basic $(printf 'test:pw' | base64)"
U=http://127.0.0.1:${PORT:-18216}
get() { curl -s -H "$AUTH" "$U$1"; }
post() { curl -s -H "$AUTH" -H 'Content-Type: application/json' -X POST -d "$2" "$U$1"; }
mouse() { post /mouse "{\"action\":\"$1\",\"x\":$2,\"y\":$3}"; }
click() { mouse move $1 $2; mouse down $1 $2; mouse up $1 $2; }
key() { post /key "{\"action\":\"down\",\"key\":\"$1\"}"; post /key "{\"action\":\"up\",\"key\":\"$1\"}"; }
text() { post /text "{\"text\":\"$1\"}"; }
mkdir -p evidence-216/shots
shot() { curl -s -H "$AUTH" "$U/screenshot" -o "evidence-216/shots/${RUN:-x}-$1.png"; echo "shot $1"; }
snap() { sleep ${2:-2}; shot "$1"; get /tree > evidence-216/tree.json; }
waitready() { for i in $(seq 1 120); do get /status | grep -q '"ready":true' && break; sleep 1; done; sleep 3; }
