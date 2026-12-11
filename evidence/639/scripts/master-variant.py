"""Turns the tests of the fix into tests which build on master: master's save_or_create(),
remove_one(), save_physical_printer(), create_or_save_physical_printer() and remove_uuid() report
no failure, so the checks of the returned result are left out. All other checks stay."""
import re, sys
root = sys.argv[1]
def edit(rel, pairs):
    p = f"{root}/{rel}"
    s = open(p).read()
    for old, new in pairs:
        if old not in s:
            sys.exit(f"{rel}: not found: {old[:80]!r}")
        s = s.replace(old, new)
    open(p, "w").write(s)

edit("src/slic3r-shared/test/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorageTests.cpp", [
    ("""        CHECK_FALSE(
            storage.save_or_create(with_host(storage, "a-longer-name-of-the-host.local"))
                .has_value()
        );""", """        storage.save_or_create(with_host(storage, "a-longer-name-of-the-host.local"));"""),
    ("""    const auto saved = storage.save_or_create(with_host(storage, "saved.local"));
    CHECK_FALSE(saved.has_value());
    if (!saved.has_value()) {
        CHECK(saved.error().find(canonical.filename().string()) != std::string::npos);
    }""", """    storage.save_or_create(with_host(storage, "saved.local"));"""),
    ("""    const auto saved = storage.save_or_create(printer);
    CHECK_FALSE(saved.has_value());""", """    storage.save_or_create(printer);"""),
    ("""    const auto removed = storage.remove_one(UUID);
    CHECK_FALSE(removed.has_value());""", """    storage.remove_one(UUID);"""),
])
edit("src/slic3r-shared/test/Slic3r/Biz/HwConfigMutationTests.cpp", [
    ("CHECK_FALSE(storage.save_or_create(printer).has_value());", "storage.save_or_create(printer);"),
    ("CHECK_FALSE(storage.remove_one(STORED_PRINTER_UUID).has_value());", "storage.remove_one(STORED_PRINTER_UUID);"),
    ("save_physical_printer(*loaded).value()", "save_physical_printer(*loaded)"),
])
edit("src/slic3r-shared/test/Slic3r/Biz/ResultExport/ExportNameParserTests.cpp", [
    ("save_physical_printer(printer).value()", "save_physical_printer(printer)"),
])
p = f"{root}/src/slic3r-shared/test/Slic3r/Biz/ProjectInteractorTests.cpp"
s = open(p).read()
s = s.replace(").value());", "));").replace("other.save_or_create(printer).value();", "other.save_or_create(printer).uuid;")
for old, new in [
    ("""        const auto stored = physical_printers().create_or_save_physical_printer(edited);
        REQUIRE_FALSE(stored.has_value());
        CHECK_FALSE(stored.error().empty());""",
     """        // Master: false only when the user cancels, true when the printer is taken as saved.
        const bool stored = physical_printers().create_or_save_physical_printer(edited);
        CHECK_FALSE(stored);"""),
    ("""        const auto stored = physical_printers().save_physical_printer(added);
        CHECK_FALSE(stored.has_value());""",
     """        physical_printers().save_physical_printer(added);"""),
    ("""        const auto removed = physical_printers().remove_uuid(uuid);
        CHECK_FALSE(removed.has_value());""",
     """        physical_printers().remove_uuid(uuid);"""),
]:
    if old not in s:
        sys.exit(f"ProjectInteractorTests: not found: {old[:80]!r}")
    s = s.replace(old, new)
open(p, "w").write(s)
print("master variant written")
