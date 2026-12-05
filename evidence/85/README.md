# #85: "Save as mesh" in a CAD program does not load the mesh on macOS (E04)

macOS delivers files opened from Finder, by "Open With" or by another application (e.g. the
"Save as mesh" hand-off of a CAD program) as an open-documents Apple Event. wxWidgets passes it to
`wxApp::MacOpenFiles()`, which `DesktopApp` did not override, so the files were dropped.

The fix adds `DesktopApp::MacOpenFiles()`, a thin adapter that converts the file names and calls
`DesktopApp::open_files()`. That is the same entry point the command line uses, and it is exercised
end-to-end on Linux in [evidence/84](../84/README.md) (before: empty plater; after: models and
projects loaded, unsupported files reported). Files that arrive before the presets are loaded are
kept and opened after the initialisation, together with the command line files.

**Not run on macOS.** No macOS machine is available to this effort, so the Apple Event path itself
was not executed. The handler is checked by code review: it overrides the wxWidgets 3 signature
`virtual void MacOpenFiles(const wxArrayString&)`, compiled only under `__APPLE__`. wxWidgets sets
`NSTreatUnknownArgumentsAsOpen` to `NO`, so on macOS command line files are not delivered a second
time as an event.
