/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 hidetzu */
/*
 * UEFI types and tables (only the parts the loader uses).
 *
 * Names, field order and values were written from the sections of the UEFI
 * Specification 2.11 (UEFI Forum, 2024-11). The numbers in each comment are
 * the section and table numbers of that specification. For the meaning and the
 * rules in detail, see that section of the specification. The field order was
 * compared with the EDK II MdePkg headers and found to match (nothing was copied).
 *
 * Functions in a table that are not used only reserve their slot as void *; the
 * offsets of the used functions and the sizes of the structures are checked with
 * _Static_assert. What was read is listed in SOURCES.md.
 */
#pragma once

/* Basic types (2.3.1 Table 2.3). The mapping to C types is for x86_64 */
typedef unsigned long long UINT64;
typedef unsigned int UINT32;
typedef unsigned short UINT16;
typedef unsigned char UINT8;
typedef long long INT64;
typedef int INT32;
typedef short INT16;
typedef UINT64 UINTN; /* an integer as wide as an address (8 bytes on x86_64) */
/*
 * 1 byte. Only 0 and 1 are defined values, so this is a 1-byte integer rather
 * than C's _Bool (storing anything other than 0 or 1 in it is undefined)
 */
typedef UINT8 BOOLEAN;
typedef unsigned short CHAR16; /* one UCS-2 character */
typedef UINTN EFI_STATUS;
typedef void *EFI_HANDLE;
typedef UINT64 EFI_PHYSICAL_ADDRESS; /* 7.2.1 */

_Static_assert(sizeof(UINTN) == sizeof(void *), "UINTN is pointer-sized");
_Static_assert(sizeof(BOOLEAN) == 1, "BOOLEAN is 1 byte");
_Static_assert(sizeof(CHAR16) == 2, "CHAR16 is 2 bytes");

/*
 * Name of a protocol: a 128-bit number (GUID) (layout in 7.3.2).
 * Aligned on a 64-bit boundary as 2.3.1 Table 2.3 requires. Its address is
 * passed to the firmware (HandleProtocol, LocateProtocol), so this also meets
 * the 2.3.1 rule that pointers passed must be aligned for their type
 */
typedef struct {
  UINT32 Data1;
  UINT16 Data2;
  UINT16 Data3;
  UINT8 Data4[8];
} __attribute__((aligned(8))) EFI_GUID;

_Static_assert(sizeof(EFI_GUID) == 16, "EFI_GUID is 16 bytes");
_Static_assert(_Alignof(EFI_GUID) == 8, "EFI_GUID is 8-byte aligned");

typedef struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;
typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

/*
 * Status codes (Appendix D). Success is 0 (Table D.2). Errors have the top bit
 * set (Table D.1) and the rest is the code (Table D.3)
 */
#define EFI_SUCCESS 0
#define EFI_BUFFER_TOO_SMALL (0x8000000000000000ULL | 5)
#define EFI_NOT_FOUND (0x8000000000000000ULL | 14)

/*
 * Values of EFI_MEMORY_TYPE and EFI_ALLOCATE_TYPE (7.2.1). The enums are not
 * used; only the values needed are #defined
 */
#define EfiLoaderData 2    /* PoolType of AllocatePool: application data */
#define EfiConventionalMemory 7 /* free RAM */
#define AllocateAnyPages 0 /* Type of AllocatePages: the firmware chooses the address */
#define AllocateAddress 2  /* Type of AllocatePages: at the given address */

/*
 * One entry of the memory map (EFI_MEMORY_DESCRIPTOR, 7.2.3). Entries in the map
 * are DescriptorSize bytes apart as returned by GetMemoryMap, not this size
 * (fields may be added at the end)
 */
typedef struct {
  UINT32 Type; /* EFI_MEMORY_TYPE */
  EFI_PHYSICAL_ADDRESS PhysicalStart;
  UINT64 VirtualStart;
  UINT64 NumberOfPages; /* number of 4 KiB pages */
  UINT64 Attribute;
} EFI_MEMORY_DESCRIPTOR;

_Static_assert(__builtin_offsetof(EFI_MEMORY_DESCRIPTOR, PhysicalStart) == 8,
               "PhysicalStart is at 8");
_Static_assert(sizeof(EFI_MEMORY_DESCRIPTOR) == 40, "EFI_MEMORY_DESCRIPTOR is 40 bytes");

/* Header common to UEFI tables (4.2.1). Signature tells which table it is */
typedef struct {
  UINT64 Signature;
  UINT32 Revision;
  UINT32 HeaderSize;
  UINT32 CRC32;
  UINT32 Reserved;
} EFI_TABLE_HEADER;

_Static_assert(sizeof(EFI_TABLE_HEADER) == 24, "EFI_TABLE_HEADER is 24 bytes");

/* "IBI SYST" read as 8 little-endian bytes (4.3.1) */
#define EFI_SYSTEM_TABLE_SIGNATURE 0x5453595320494249ULL

/* Current state of the text console (SIMPLE_TEXT_OUTPUT_MODE, 12.4.1) */
typedef struct {
  INT32 MaxMode;       /* number of modes */
  INT32 Mode;          /* current mode number */
  INT32 Attribute;     /* color */
  INT32 CursorColumn;
  INT32 CursorRow;
  BOOLEAN CursorVisible; /* whether the cursor is shown */
} SIMPLE_TEXT_OUTPUT_MODE;

_Static_assert(__builtin_offsetof(SIMPLE_TEXT_OUTPUT_MODE, CursorVisible) == 20,
               "CursorVisible is at 20");
_Static_assert(sizeof(SIMPLE_TEXT_OUTPUT_MODE) == 24,
               "SIMPLE_TEXT_OUTPUT_MODE is 24 bytes");

/*
 * Text output (12.4.1). A table of function pointers. The ones used (OutputString
 * 12.4.3, QueryMode 12.4.5, SetMode 12.4.6, ClearScreen 12.4.8) and Mode have
 * types. The others are void * to keep the layout.
 */
struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
  void *Reset;
  /* Print a string. This is the table itself (ConOut) */
  EFI_STATUS (*OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                             CHAR16 *String);
  void *TestString;
  /* Number of columns and rows of mode ModeNumber */
  EFI_STATUS (*QueryMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                          UINTN ModeNumber, UINTN *Columns, UINTN *Rows);
  /* Switch to mode ModeNumber (this also clears the screen) */
  EFI_STATUS (*SetMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                        UINTN ModeNumber);
  void *SetAttribute;
  EFI_STATUS (*ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
  void *SetCursorPosition;
  void *EnableCursor;
  SIMPLE_TEXT_OUTPUT_MODE *Mode;
};

_Static_assert(__builtin_offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, OutputString) == 8,
               "OutputString is at 8");
_Static_assert(__builtin_offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, QueryMode) == 24,
               "QueryMode is at 24");
_Static_assert(__builtin_offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, SetMode) == 32,
               "SetMode is at 32");
_Static_assert(__builtin_offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, ClearScreen) == 48,
               "ClearScreen is at 48");
_Static_assert(__builtin_offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, Mode) == 72,
               "Mode is at 72");

/* How to reset (EFI_RESET_TYPE, 8.5.1.1) */
typedef enum {
  EfiResetCold,            /* same as a power cycle */
  EfiResetWarm,            /* restart only the CPU */
  EfiResetShutdown,        /* power off */
  EfiResetPlatformSpecific /* defined by the GUID in ResetData */
} EFI_RESET_TYPE;

/* Time (EFI_TIME, 8.3.1) */
typedef struct {
  UINT16 Year;
  UINT8 Month, Day, Hour, Minute, Second, Pad1;
  UINT32 Nanosecond;
  INT16 TimeZone; /* offset from UTC in minutes. Localtime = UTC - TimeZone */
  UINT8 Daylight, Pad2;
} EFI_TIME;

_Static_assert(__builtin_offsetof(EFI_TIME, Nanosecond) == 8, "Nanosecond is at 8");
_Static_assert(__builtin_offsetof(EFI_TIME, TimeZone) == 12, "TimeZone is at 12");
_Static_assert(sizeof(EFI_TIME) == 16, "EFI_TIME is 16 bytes");

/* With this TimeZone value, the time is local time and the offset is unknown (8.3.1) */
#define EFI_UNSPECIFIED_TIMEZONE 0x07FF

/*
 * Runtime Services (4.5.1): firmware functions that stay usable while the OS runs.
 * After Hdr comes a table of function pointers. Only GetTime (8.3.1) and
 * ResetSystem (8.5.1.1) have types; the others are void * to keep the layout.
 * GetTime's Capabilities (EFI_TIME_CAPABILITIES *) is not used, so it is
 * void *. The real table continues after ResetSystem with UpdateCapsule and more
 */
typedef struct {
  EFI_TABLE_HEADER Hdr;
  EFI_STATUS (*GetTime)(EFI_TIME *Time, void *Capabilities);
  void *SetTime;
  void *GetWakeupTime;
  void *SetWakeupTime;
  void *SetVirtualAddressMap;
  void *ConvertPointer;
  void *GetVariable;
  void *GetNextVariableName;
  void *SetVariable;
  void *GetNextHighMonotonicCount;
  /* Reset the machine. Does not return */
  void (*ResetSystem)(EFI_RESET_TYPE ResetType, EFI_STATUS ResetStatus,
                      UINTN DataSize, void *ResetData);
} EFI_RUNTIME_SERVICES;

_Static_assert(__builtin_offsetof(EFI_RUNTIME_SERVICES, GetTime) == 24,
               "GetTime is at 24");
_Static_assert(__builtin_offsetof(EFI_RUNTIME_SERVICES, ResetSystem) == 104,
               "ResetSystem is at 104");

/*
 * Boot Services (4.4.1): firmware functions usable until ExitBootServices.
 * More than 40 function pointers. Slots that are not used are reserved by
 * unnamed arrays.
 */
typedef struct {
  EFI_TABLE_HEADER Hdr;
  void *Skip0a[2]; /* RaiseTPL, RestoreTPL */
  /*
   * Allocate memory in pages (4 KiB) (7.2.1). With Type AllocateAddress, the
   * pages at the physical address in *Memory are allocated exactly there.
   * Type and MemoryType are enums (4 bytes by 2.3.1 Table 2.3)
   */
  EFI_STATUS (*AllocatePages)(UINT32 Type, UINT32 MemoryType, UINTN Pages,
                              EFI_PHYSICAL_ADDRESS *Memory);
  void *FreePages;
  /*
   * Get the memory map (7.2.3). If *MemoryMapSize is too small, returns
   * EFI_BUFFER_TOO_SMALL and puts the needed size in *MemoryMapSize.
   * *MapKey identifies the version of the map; pass it to ExitBootServices
   */
  EFI_STATUS (*GetMemoryMap)(UINTN *MemoryMapSize, void *MemoryMap,
                             UINTN *MapKey, UINTN *DescriptorSize,
                             UINT32 *DescriptorVersion);
  /*
   * Allocate Size bytes and put the address in *Buffer (7.2.4).
   * PoolType says what the memory is for (EfiLoaderData = 2: application data)
   */
  EFI_STATUS (*AllocatePool)(UINT32 PoolType, UINTN Size, void **Buffer);
  void *Skip0b[10]; /* FreePool through UninstallProtocolInterface */
  /* Get the address of a protocol table on a Handle (a device or an image) (7.3.7) */
  EFI_STATUS (*HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol,
                               void **Interface);
  void *Skip1a[9]; /* Reserved through UnloadImage */
  /*
   * End the firmware's Boot Services and hand the machine to the OS (7.4.6).
   * Fails (EFI_INVALID_PARAMETER) if MapKey is not the current map version
   */
  EFI_STATUS (*ExitBootServices)(EFI_HANDLE ImageHandle, UINTN MapKey);
  void *Skip1b[1]; /* GetNextMonotonicCount */
  /* Busy-wait. The unit is microseconds (7.5.2) */
  EFI_STATUS (*Stall)(UINTN Microseconds);
  /*
   * Set the watchdog (resets the machine when it expires) (7.5.1).
   * Timeout is in seconds; 0 stops it. The boot manager sets it to 5 minutes
   * before starting an application (3.1.2, 7.5.1. On QEMU a stopped loader was
   * reset after 301 seconds)
   */
  EFI_STATUS (*SetWatchdogTimer)(UINTN Timeout, UINT64 WatchdogCode,
                                 UINTN DataSize, CHAR16 *WatchdogData);
  void *Skip2[7]; /* ConnectController through LocateHandleBuffer */
  /* Find a protocol by GUID and put the address of its table in *Interface (7.3.16) */
  EFI_STATUS (*LocateProtocol)(EFI_GUID *Protocol, void *Registration,
                               void **Interface);
} EFI_BOOT_SERVICES;

_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, AllocatePages) == 40,
               "AllocatePages is at 40");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, GetMemoryMap) == 56,
               "GetMemoryMap is at 56");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, AllocatePool) == 64,
               "AllocatePool is at 64");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, HandleProtocol) == 152,
               "HandleProtocol is at 152");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, ExitBootServices) == 232,
               "ExitBootServices is at 232");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, Stall) == 248,
               "Stall is at 248");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, SetWatchdogTimer) == 256,
               "SetWatchdogTimer is at 256");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, LocateProtocol) == 320,
               "LocateProtocol is at 320");

/*
 * Loaded Image Protocol (9.1.1): what the firmware knows about a loaded
 * application (here, the loader itself). It is on the image handle passed
 * to efi_main.
 */
extern EFI_GUID loaded_image_guid;

typedef struct {
  UINT32 Revision;
  EFI_HANDLE ParentHandle; /* what started this application (a boot menu, for example) */
  void *SystemTable;
  EFI_HANDLE DeviceHandle; /* the device (partition) this application was loaded from */
  void *FilePath;          /* which file on that device */
  void *Reserved;
  UINT32 LoadOptionsSize;
  void *LoadOptions;
  void *ImageBase; /* where the application is in memory */
  UINT64 ImageSize;
  /* The real structure continues with ImageCodeType, ImageDataType and Unload */
} EFI_LOADED_IMAGE_PROTOCOL;

_Static_assert(__builtin_offsetof(EFI_LOADED_IMAGE_PROTOCOL, DeviceHandle) ==
                   24,
               "DeviceHandle is at 24");
_Static_assert(__builtin_offsetof(EFI_LOADED_IMAGE_PROTOCOL, ImageSize) == 72,
               "ImageSize is at 72");

/*
 * Device Path Protocol (10.2): the "address" of a device as a sequence of nodes.
 * Each node starts with a type, a sub-type and a length (varies per node;
 * 2 bytes, little endian) (10.3.1 Table 10.1), and the path ends with a node of
 * type 0x7f (Table 10.2). A node can start at any address (byte alignment).
 * It is on the DeviceHandle (the partition)
 */
extern EFI_GUID device_path_guid;

typedef struct _EFI_DEVICE_PATH_PROTOCOL {
  UINT8 Type;
  UINT8 SubType;
  UINT8 Length[2];
} EFI_DEVICE_PATH_PROTOCOL;

_Static_assert(sizeof(EFI_DEVICE_PATH_PROTOCOL) == 4,
               "EFI_DEVICE_PATH_PROTOCOL is 4 bytes");

/*
 * Type and sub-type values. The specification only lists the values in tables
 * without C names, so these names are our own
 */
#define DEVICE_PATH_TYPE_MEDIA 0x04 /* 10.3.1 Table 10.1 */
#define DEVICE_PATH_TYPE_END 0x7f   /* 10.3.1 Table 10.2 */
#define DEVICE_PATH_SUBTYPE_HARD_DRIVE 0x01 /* 10.3.5.1 Table 10.54 */

/*
 * Hard Drive node (10.3.5.1 Table 10.54; the name comes from the table title and
 * the field names from the table rows). For GPT, PartitionSignature is the 16
 * bytes of the "unique partition GUID" of the partition table entry, as is
 */
typedef struct {
  EFI_DEVICE_PATH_PROTOCOL Header; /* type 4, sub-type 1, length 42 */
  UINT32 PartitionNumber;          /* starts at 1 */
  UINT64 PartitionStart;           /* first LBA */
  UINT64 PartitionSize;            /* number of sectors */
  UINT8 PartitionSignature[16];
  UINT8 PartitionFormat; /* PARTITION_FORMAT_* */
  UINT8 SignatureType;   /* DISK_SIGNATURE_* */
} __attribute__((packed)) HARD_DRIVE_MEDIA_DEVICE_PATH;

#define PARTITION_FORMAT_MBR 0x01
#define PARTITION_FORMAT_GPT 0x02
#define DISK_SIGNATURE_NONE 0x00
#define DISK_SIGNATURE_MBR 0x01 /* the 4-byte MBR signature */
#define DISK_SIGNATURE_GUID 0x02

_Static_assert(__builtin_offsetof(HARD_DRIVE_MEDIA_DEVICE_PATH, PartitionNumber) == 4,
               "PartitionNumber is at 4");
_Static_assert(__builtin_offsetof(HARD_DRIVE_MEDIA_DEVICE_PATH, PartitionStart) == 8,
               "PartitionStart is at 8");
_Static_assert(__builtin_offsetof(HARD_DRIVE_MEDIA_DEVICE_PATH, PartitionSize) == 16,
               "PartitionSize is at 16");
_Static_assert(__builtin_offsetof(HARD_DRIVE_MEDIA_DEVICE_PATH, PartitionSignature) == 24,
               "PartitionSignature is at 24");
_Static_assert(__builtin_offsetof(HARD_DRIVE_MEDIA_DEVICE_PATH, PartitionFormat) == 40,
               "PartitionFormat is at 40");
_Static_assert(__builtin_offsetof(HARD_DRIVE_MEDIA_DEVICE_PATH, SignatureType) == 41,
               "SignatureType is at 41");
_Static_assert(sizeof(HARD_DRIVE_MEDIA_DEVICE_PATH) == 42,
               "HARD_DRIVE_MEDIA_DEVICE_PATH is 42 bytes");

/*
 * Simple File System Protocol (13.4.1) and File Protocol (13.5.1).
 * On (the handle of) a FAT partition. OpenVolume (13.4.2) opens the root
 * directory, and Open (13.5.2) opens files from there.
 */
extern EFI_GUID simple_fs_guid;

typedef struct _EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;

typedef struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
  UINT64 Revision;
  /* Open the root directory (\) and put it in *Root */
  EFI_STATUS (*OpenVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This,
                           EFI_FILE_PROTOCOL **Root);
};

_Static_assert(__builtin_offsetof(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL, OpenVolume) == 8,
               "OpenVolume is at 8");

/* OpenMode of Open (13.5.2). CREATE must be used together with READ and WRITE */
#define EFI_FILE_MODE_READ 0x0000000000000001ULL
#define EFI_FILE_MODE_WRITE 0x0000000000000002ULL
#define EFI_FILE_MODE_CREATE 0x8000000000000000ULL

/* One open file or directory. This is the table itself */
struct _EFI_FILE_PROTOCOL {
  UINT64 Revision;
  /* Open FileName relative to This (a directory) and put it in *NewHandle (13.5.2) */
  EFI_STATUS (*Open)(EFI_FILE_PROTOCOL *This, EFI_FILE_PROTOCOL **NewHandle,
                     CHAR16 *FileName, UINT64 OpenMode, UINT64 Attributes);
  EFI_STATUS (*Close)(EFI_FILE_PROTOCOL *This); /* 13.5.3 */
  /* Delete the file and close it (13.5.4) */
  EFI_STATUS (*Delete)(EFI_FILE_PROTOCOL *This);
  /* Read *BufferSize bytes. The number read comes back in *BufferSize (13.5.5) */
  EFI_STATUS (*Read)(EFI_FILE_PROTOCOL *This, UINTN *BufferSize, void *Buffer);
  /* Write *BufferSize bytes. The number written comes back in *BufferSize (13.5.6) */
  EFI_STATUS (*Write)(EFI_FILE_PROTOCOL *This, UINTN *BufferSize,
                      void *Buffer);
  /* Current read/write position (bytes from the start of the file. 13.5.12) */
  EFI_STATUS (*GetPosition)(EFI_FILE_PROTOCOL *This, UINT64 *Position);
  /* Set the position. 0xffffffffffffffff moves to the end of the file (13.5.11) */
  EFI_STATUS (*SetPosition)(EFI_FILE_PROTOCOL *This, UINT64 Position);
  /* The real table continues with GetInfo, SetInfo, Flush and more */
};

_Static_assert(__builtin_offsetof(EFI_FILE_PROTOCOL, Open) == 8, "Open is at 8");
_Static_assert(__builtin_offsetof(EFI_FILE_PROTOCOL, Read) == 32, "Read is at 32");
_Static_assert(__builtin_offsetof(EFI_FILE_PROTOCOL, Write) == 40,
               "Write is at 40");
_Static_assert(__builtin_offsetof(EFI_FILE_PROTOCOL, SetPosition) == 56,
               "SetPosition is at 56");

/*
 * GOP (Graphics Output Protocol, 12.9.2). Gives the screen resolution and the
 * address of the frame buffer (the memory holding the screen's pixels).
 */
extern EFI_GUID gop_guid;

/*
 * The order of red, green and blue within one pixel (4 bytes). The last enum
 * value, PixelFormatMax, is not used and not defined here
 */
typedef enum {
  PixelRedGreenBlueReserved8BitPerColor, /* byte 0 is red */
  PixelBlueGreenRedReserved8BitPerColor, /* byte 0 is blue */
  PixelBitMask,                          /* given by the masks in PixelInformation */
  PixelBltOnly                           /* no direct frame buffer access */
} EFI_GRAPHICS_PIXEL_FORMAT;

_Static_assert(sizeof(EFI_GRAPHICS_PIXEL_FORMAT) == 4,
               "an enum is 4 bytes (2.3.1 Table 2.3)");

typedef struct {
  UINT32 RedMask;
  UINT32 GreenMask;
  UINT32 BlueMask;
  UINT32 ReservedMask;
} EFI_PIXEL_BITMASK;

typedef struct {
  UINT32 Version;
  UINT32 HorizontalResolution; /* pixels across */
  UINT32 VerticalResolution;   /* pixels down */
  EFI_GRAPHICS_PIXEL_FORMAT PixelFormat;
  EFI_PIXEL_BITMASK PixelInformation;
  UINT32 PixelsPerScanLine; /* pixels per line; may be larger than the horizontal resolution */
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

_Static_assert(__builtin_offsetof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION, PixelInformation) == 16,
               "PixelInformation is at 16");
_Static_assert(sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) == 36,
               "EFI_GRAPHICS_OUTPUT_MODE_INFORMATION is 36 bytes");

typedef struct {
  UINT32 MaxMode;
  UINT32 Mode; /* current graphics mode number */
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
  UINTN SizeOfInfo;
  EFI_PHYSICAL_ADDRESS FrameBufferBase; /* physical address of the frame buffer */
  UINTN FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

_Static_assert(__builtin_offsetof(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE, FrameBufferBase) == 24,
               "FrameBufferBase is at 24");
_Static_assert(sizeof(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE) == 40,
               "EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE is 40 bytes");

/*
 * The struct tag is the same as the typedef. The tag in the specification is
 * EFI_GRAPHICS_OUTPUT_PROTCOL (one letter differs)
 */
typedef struct EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;

struct EFI_GRAPHICS_OUTPUT_PROTOCOL {
  /* Put the description of mode ModeNumber in *Info (12.9.2.1) */
  EFI_STATUS (*QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
                          UINT32 ModeNumber, UINTN *SizeOfInfo,
                          EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info);
  void *SetMode;
  void *Blt;
  EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
};

_Static_assert(__builtin_offsetof(EFI_GRAPHICS_OUTPUT_PROTOCOL, Mode) == 24,
               "Mode is at 24");

/*
 * One configuration table entry (4.6.1). The tables the firmware provides (ACPI,
 * SMBIOS and so on) as pairs of a GUID and an address
 */
typedef struct {
  EFI_GUID VendorGuid;
  void *VendorTable;
} EFI_CONFIGURATION_TABLE;

/* SystemTable (4.3.1), up to the configuration table (used to find the ACPI RSDP) */
typedef struct {
  EFI_TABLE_HEADER Hdr;
  CHAR16 *FirmwareVendor;
  UINT32 FirmwareRevision;
  EFI_HANDLE ConsoleInHandle;
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
  EFI_HANDLE ConsoleOutHandle;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
  EFI_HANDLE StandardErrorHandle;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
  EFI_RUNTIME_SERVICES *RuntimeServices;
  EFI_BOOT_SERVICES *BootServices;
  UINTN NumberOfTableEntries;
  EFI_CONFIGURATION_TABLE *ConfigurationTable;
} EFI_SYSTEM_TABLE;

_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, FirmwareRevision) == 32,
               "FirmwareRevision is at 32");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, ConOut) == 64,
               "ConOut is at 64");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, StdErr) == 80,
               "StdErr is at 80");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, RuntimeServices) == 88,
               "RuntimeServices is at 88");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, BootServices) == 96,
               "BootServices is at 96");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, ConfigurationTable) == 112,
               "ConfigurationTable is at 112");
_Static_assert(sizeof(EFI_CONFIGURATION_TABLE) == 24, "a configuration table entry is 24 bytes");

/* Configuration table GUIDs (efi.c), used to find the ACPI RSDP */
extern EFI_GUID acpi20_guid;
extern EFI_GUID acpi10_guid;
