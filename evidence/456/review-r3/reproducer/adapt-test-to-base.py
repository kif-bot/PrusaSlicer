#!/usr/bin/env python3
"""Adapts HwConfigMutationTests.cpp of the PR head to the API of 97aa40191f, for the "before" run.

Usage: adapt-test-to-base.py <test file of the head> <output file>
Only two calls differ: the project is created from the members of PresetAndConfig, and 97aa40191f
has no list of stored printers which could not be loaded.
"""
import sys
src=open(sys.argv[1]).read()
a='project_interactor->new_project_with_preset(*loaded)'
assert src.count(a)==1
src=src.replace(a,'project_interactor->new_project_with_preset(loaded->preset_metadata, loaded->config_pack)')
old='''    stored_printer_failure(const Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage& storage)
    {
        for (const auto& failure : storage.load_failures()) {
            if (failure.file_name == stored_printer_path().filename().string()) {
                return failure.reason;
            }
        }
        return std::nullopt;
    }'''
assert src.count(old)==1
src=src.replace(old,'''    stored_printer_failure(const Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage&)
    {
        // 97aa40191f has no way to report a stored printer which was not loaded.
        return std::nullopt;
    }''')
open(sys.argv[2],'w').write(src)
