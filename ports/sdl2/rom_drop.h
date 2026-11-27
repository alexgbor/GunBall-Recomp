/*
    Name:        rom_drop.h
    Description: drag-and-drop window that asks for gunball.zip and nitrobal.zip when the ROM set is incomplete
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_ROM_DROP_H
#define GUNBALL_ROM_DROP_H

#include "gunball/rom_set.h"

#include <stdbool.h>
#include <stddef.h>

/* Shows a window waiting for gunball.zip and nitrobal.zip (drag-and-drop). Copies dropped zips into keep_folder.
   Returns true when all 22 ROM files have been found, false if the user closes the window. */
bool rom_drop_screen(gb_rom_set *set, const char *keep_folder, char *folder, size_t folder_size);

#endif
