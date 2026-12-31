// SPDX-License-Identifier: GPL-2.0-or-later
// Little-endian RAM handoff between x86-64 GRUB and the initramfs.
// Fixed variables plus bounded config stores discovered in live forms.
#ifndef REBIT_PREBOOT_H
#define REBIT_PREBOOT_H
#include <stdint.h>
#define RB_MAGIC 0x32484252u
#define RB_MAX_HII (16u * 1024 * 1024)
#define RB_MAX_STORE 65535u
#define RB_GUID                                                                \
  0x8be4df61, 0x93ca, 0x11d2, {0xaa, 0x0d, 0, 0xe0, 0x98, 3, 0x2b, 0x8c}
struct rb_guid {
  uint32_t a;
  uint16_t b, c;
  uint8_t d[8];
};
struct rb_key {
  const char *name;
  struct rb_guid guid;
};
static struct rb_key rb_keys[] = {
    {"Setup",
     {0xec87d643,
      0xeba4,
      0x4bb5,
      {0xa1, 0xe5, 0x3f, 0x3e, 0x36, 0xb2, 0x0d, 0xa9}}},
    {"AmdSetup",
     {0x3a997502,
      0x647a,
      0x4c82,
      {0x99, 0x8e, 0x52, 0xef, 0x94, 0x86, 0xa2, 0x47}}},
    {"AMD_PBS_SETUP",
     {0xa339d746,
      0xf678,
      0x49b3,
      {0x9f, 0xc7, 0x54, 0xce, 0x0f, 0x9d, 0xf2, 0x26}}},
    {"AOD_SETUP",
     {0x5ed15dc0,
      0xedef,
      0x4161,
      {0x91, 0x51, 0x60, 0x14, 0xc4, 0xcc, 0x63, 0x0c}}},
    {"UsbSupport",
     {0xec87d643,
      0xeba4,
      0x4bb5,
      {0xa1, 0xe5, 0x3f, 0x3e, 0x36, 0xb2, 0x0d, 0xa9}}},
    {"MainFormState",
     {0x7235c51c,
      0x0c80,
      0x4cab,
      {0x87, 0xac, 0x3b, 0x08, 0x4a, 0x63, 0x04, 0xb1}}},
    {"SECUREBOOT_CONFIGURATION",
     {0x5daf50a5,
      0xea81,
      0x4de2,
      {0x8f, 0x9b, 0xca, 0xbd, 0xa9, 0xcf, 0x5c, 0x14}}},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {"SecureBoot", {RB_GUID}},
    {"SetupMode", {RB_GUID}},
    {"BootCurrent", {RB_GUID}},
    {"Timeout", {RB_GUID}},
    {"BootOrder", {RB_GUID}},
    {"PlatformLang", {RB_GUID}},
    {"AuditMode", {RB_GUID}},
    {"DeployedMode", {RB_GUID}},
    {"VendorKeys", {RB_GUID}},
    {"BootNext", {RB_GUID}}};
#define RB_KEYS (sizeof rb_keys / sizeof rb_keys[0])
#define RB_STORES 15
#define RB_FIXED 7
struct rb_header {
  uint32_t magic, status, hii, routed, length[RB_KEYS];
};
enum { RB_OK, RB_NO_PROTOCOL, RB_EXPORT_FAILED, RB_TOO_LARGE, RB_LOW_MEMORY };
#endif
