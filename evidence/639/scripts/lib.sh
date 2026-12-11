# Helpers for the command files.
AUTH="Authorization: Basic $(printf 'test:pw' | base64)"
U=http://127.0.0.1:${PORT:-18639}
get() { curl -s -H "$AUTH" "$U$1"; }
post() { curl -s -H "$AUTH" -H 'Content-Type: application/json' -X POST -d "$2" "$U$1"; }
mouse() { post /mouse "{\"action\":\"$1\",\"x\":$2,\"y\":$3}"; }
click() { mouse move $1 $2; mouse down $1 $2; mouse up $1 $2; }
key() { post /key "{\"action\":\"down\",\"key\":\"$1\"}"; post /key "{\"action\":\"up\",\"key\":\"$1\"}"; }
text() { post /text "{\"text\":\"$1\"}"; }
shot() { curl -s -H "$AUTH" "$U/screenshot" -o "evidence-639/shots/$1.png"; echo "shot $1"; }
mkdir -p evidence-639/shots
snap() { sleep ${2:-2}; shot "$1"; get /tree > evidence-639/tree.json; }
selectall() { post /key '{"action":"down","key":"a","mods":["ctrl"]}'; post /key '{"action":"up","key":"a"}'; }
