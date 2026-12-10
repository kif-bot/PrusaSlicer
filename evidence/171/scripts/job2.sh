# Corpus with #742/#743 applied to both builds, so that only #171 differs.
cp -r c171/det/. .
cp -r c171/master/. .
cmake --build build-u26 -j16 --target slic3r-app-launcher > build3.log 2>&1; echo build-base=$?
rm -rf corpus2-master corpus2-fix; bash c171/corpus.sh corpus2-master
cp -r c171/fix/. .
cmake --build build-u26 -j16 --target slic3r-app-launcher > build4.log 2>&1; echo build-fix=$?
bash c171/corpus.sh corpus2-fix
for f in corpus2-master/*.gcode; do b=$(basename $f); echo "$b difflines=$(diff <(grep -v '^; generated\|"time"\|config_id\|"id"' $f) <(grep -v '^; generated\|"time"\|config_id\|"id"' corpus2-fix/$b) | wc -l)"; done
