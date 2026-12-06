# Command line: --export-3mf over an existing project file

`id -u` in the test environment: 1000

## invalid_name
exit code: 1
previous project file: intact (5f04f65e9648e67a)
files in the folder: project.3mf 
messages:
    [2026-12-06 22:28:50.560] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.
    [2026-12-06 22:28:50.560] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:28:51.127] [error] [ProjectInteractor.cpp:767] Saving the project failed: [json.exception.type_error.316] invalid UTF-8 byte at index 5: 0xFF
    Saving the project failed: [json.exception.type_error.316] invalid UTF-8 byte at index 5: 0xFF
    File export to name/project.3mf failed

## full_disk
exit code: 1
previous project file: intact (33ac08a3f74dc8f4)
files in the folder: project.3mf 
messages:
    [2026-12-06 22:28:52.386] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.
    [2026-12-06 22:28:52.386] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:28:53.112] [error] [ProjectInteractor.cpp:767] Saving the project failed: Unable to add "3D/3dmodel.model" file into archive.: Success [system:0]
    Saving the project failed: Unable to add "3D/3dmodel.model" file into archive.: Success [system:0]
    File export to full/project.3mf failed

## read_only_folder
exit code: 1
previous project file: intact (121c509685f7381e)
files in the folder: project.3mf 
messages:
    [2026-12-06 22:28:54.303] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:28:54.303] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.
    [2026-12-06 22:28:54.887] [error] [ProjectInteractor.cpp:767] Saving the project failed: Unable to save the file: Permission denied [generic:13]: "ro/project.3mf"
    Saving the project failed: Unable to save the file: Permission denied [generic:13]: "ro/project.3mf"
    File export to ro/project.3mf failed

## success
exit code: 0
previous project file: CHANGED (95743bac7f2ad464, 135360 bytes)
files in the folder: project.3mf 
messages:
    File exported to ok/project.3mf
    [2026-12-06 22:28:56.058] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:28:56.058] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.

permissions of a new project file: 644 (umask 0022)
