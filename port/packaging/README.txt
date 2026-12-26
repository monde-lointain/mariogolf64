Mario Golf port
===============

This is a native port of Mario Golf for the Nintendo 64. It contains none
of the game's models, textures, sounds, or songs. It reads them from your
own copy of the game, so you need a ROM of the US release:

    SHA-1  e2c4e7a905b29529b49a1619a401fe699224829b

The ROM can be a .z64, .v64, or .n64 file. Other releases and modified
ROMs don't work.


Start the game
--------------

Windows: extract the zip, and open mariogolf64.exe. Windows may warn you
that it doesn't know the program, as the program isn't signed.

Linux: make the AppImage executable, and open it:

    chmod +x mariogolf64-*.AppImage
    ./mariogolf64-*.AppImage

Android: open the APK file on the device, and allow the installation.

The first time, the game asks for your ROM and keeps a copy of it, so it
doesn't ask again. On Windows and Linux, you can instead put the ROM beside
the program, named baserom.us.z64.

The game needs a graphics driver that supports Vulkan.


Your save and settings
----------------------

Your save and config.ini, which holds the settings and the controls, are
in:

    Windows  %APPDATA%\mariogolf64\mariogolf64\
    Linux    ~/.local/share/mariogolf64/mariogolf64/

On Android, the app keeps them itself, and uninstalling the app deletes
them. Android may refuse to install a newer build over an older one, as
test builds are signed with different keys. Uninstall the older one first,
which deletes its save.


Report a problem
----------------

Report problems at https://github.com/monde-lointain/mariogolf64/issues.
Say which version you have. On Windows and Linux, it's the first line that
the program prints, such as "mariogolf64 1.0.0 (1a2b3c4d)". On Android,
give the name of the file, and the day that you downloaded it.


Licenses
--------

The port's code is under the MIT License, in LICENSE.txt. The notices for
the other software in the program are in third-party-notices.txt. Mario
Golf and its data belong to Nintendo and Camelot.
