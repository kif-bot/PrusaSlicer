#!/bin/bash
# Runs the two #216 tests on the head and on variants that undo one or both fixes, then builds
# the whole head and runs the full ctest. Usage (workdir root): evidence-216/variants.sh <build dir>
set -o pipefail
B=$1
E=${OUT:-evidence-216/variants}; mkdir -p $E
CMP=src/slic3r-shared/src/Slic3r/Biz/Preset/HwConfigEvaluator.cpp
FORM=src/slic3r-shared/src/Slic3r/App/PhysicalPrinterForm.cpp
cp $CMP $E/cmp.orig; cp $FORM $E/form.orig
grep -A1 'set_selected_index(static_cast<size_t>(sheet_index));' $FORM | grep -q update_save_button_state || { echo "head source not synced"; exit 3; }
run() {
  cmake --build $B -j8 --target slic3r-shared-tests 2>&1 | tail -2
  T=$(find $B -name slic3r-shared-tests -type f -perm -u+x | head -1)
  "$T" "apply_selected_hw_items stores the selected tools and sheet" 2>&1 | sed "s#$PWD/##g" > $E/$1-biz.txt; echo "$1 biz rc=$?"
  "$T" "[PhysicalPrinterForm]" 2>&1 | sed "s#$PWD/##g" > $E/$1-form.txt; echo "$1 form rc=$?"
}
old_cmp() { sed -i 's/config.sheet.id != selected_sheet->id/config.sheet.id == selected_sheet->id/' $CMP; touch $CMP; }
no_wb() { sed -i 's/m_sheet_observable_list->set_selected_index(static_cast<size_t>(sheet_index));/static_cast<void>(sheet_index);/' $FORM; touch $FORM; }
no_refresh() { sed -i '/set_selected_index(static_cast<size_t>(sheet_index));/{n;/update_save_button_state();/d}' $FORM; touch $FORM; }
restore() { cp $E/cmp.orig $CMP; cp $E/form.orig $FORM; touch $CMP $FORM; }
run head
old_cmp; run old-comparison; restore
no_wb; run no-write-back; restore
no_refresh; run no-refresh; restore
old_cmp; no_wb; run both-undone; restore
cmp -s $E/cmp.orig $CMP && cmp -s $E/form.orig $FORM && echo restored
cmake --build $B -j8 2>&1 | tail -2 || exit 1
ctest --test-dir $B -j4 --output-on-failure 2>&1 | sed "s#$PWD/##g" > $E/head-ctest.txt; tail -5 $E/head-ctest.txt
echo '==> Done.'
