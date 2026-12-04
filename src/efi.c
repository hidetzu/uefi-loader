/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * Names (GUIDs) of protocols and configuration tables. The values were written
 * from the UEFI Specification 2.11 sections named in the comments.
 */
#include "efi.h"

/* EFI_LOADED_IMAGE_PROTOCOL_GUID, 9.1.1 */
EFI_GUID loaded_image_guid = {0x5b1b31a1,
                              0x9562,
                              0x11d2,
                              {0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};

/* EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID, 13.4.1 (the specification writes it with 9 digits: 0x0964e5b22) */
EFI_GUID simple_fs_guid = {0x964e5b22,
                           0x6459,
                           0x11d2,
                           {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};

/* EFI_DEVICE_PATH_PROTOCOL_GUID, 10.2 */
EFI_GUID device_path_guid = {0x09576e91,
                             0x6d3f,
                             0x11d2,
                             {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};

/* EFI_ACPI_20_TABLE_GUID, 4.6.1.1 (tables from ACPI 2.0 on) */
EFI_GUID acpi20_guid = {0x8868e871,
                        0xe4f1,
                        0x11d3,
                        {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}};
/* ACPI_TABLE_GUID, 4.6.1.1 (ACPI 1.0 tables) */
EFI_GUID acpi10_guid = {0xeb9d2d30,
                        0x2d88,
                        0x11d3,
                        {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};

/* EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID, 12.9.2 */
EFI_GUID gop_guid = {0x9042a9de,
                     0x23dc,
                     0x4a38,
                     {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}};
