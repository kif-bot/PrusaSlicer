# Command line: --export-3mf over an existing project file

`id -u` in the test environment: 1000

## invalid_name
exit code: 134
previous project file: CHANGED (e3b0c44298fc1c14, 0 bytes)
files in the folder: project.3mf 
messages:
    [2026-12-06 22:34:42.967] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:34:42.967] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.
    terminate called after throwing an instance of 'nlohmann::json_abi_v3_12_0::detail::type_error'
      what():  [json.exception.type_error.316] invalid UTF-8 byte at index 5: 0xFF

## full_disk
exit code: 1
previous project file: CHANGED (865fb26188452fc6, 8192 bytes)
files in the folder: project.3mf 
messages:
    [2026-12-06 22:34:45.799] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:34:45.799] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.
    File export to full/project.3mf failed

## read_only_folder
exit code: 0
previous project file: CHANGED (51f214b9dbb5e963, 135362 bytes)
files in the folder: project.3mf 
messages:
    File exported to ro/project.3mf
    [2026-12-06 22:34:48.868] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.
    [2026-12-06 22:34:48.868] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.

## success
exit code: 0
previous project file: CHANGED (cea45379906e1078, 135365 bytes)
files in the folder: project.3mf 
messages:
    File exported to ok/project.3mf
    [2026-12-06 22:34:52.527] [error] [AppInstanceMessageHandlerLinux.cpp:485] listen_multicast: Dbus Messages listening terminating.
    [2026-12-06 22:34:52.527] [error] [AppInstanceMessageHandlerLinux.cpp:330] Dbus Messages listening terminating.

permissions of a new project file: 644 (umask 0022)
