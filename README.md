# CC3 Scroll Fix

This tool slows map edge scrolling in Close Combat 3 by patching `CC3.exe`.
Scrolling is otherwise too fast on modern machines.

Download latest release .exe here:
[View Releases](../../releases)

## What It Does

The patch changes two hardcoded values inside `CC3.exe`:

- the edge-scroll multiplier
- the base edge-scroll speed table

These are written at fixed file offsets, so this tool is intended for the GOG version of `CC3.exe`, but may work on other versions.

## How To Use It

1. Put `CC3ScrollFix.exe` next to `CC3.exe` if you want the tool to find the game automatically.
2. Run `CC3ScrollFix.exe`.
3. If `CC3.exe` was not found automatically, click `Browse...` and select it.
4. Click `Patch` to apply the fix and create a backup if it doesn't already exist.
5. Click `Restore` to put the original executable back from backup.

## Changing The Scroll Speed

Edit these values in `CC3ScrollFix.c`:

- `MULTIPLIER_BIAS`: changes the overall edge-scroll multiplier (probably should just leave at default.)
- `TABLE_PATCHED_ROWS`: changes the speed curve

You need to build the program again to make these changes if you feel the defaults aren't good enough.
