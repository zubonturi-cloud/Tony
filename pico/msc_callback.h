#pragma once

#include <stdbool.h>

typedef enum { SD_OWNER_NONE, SD_OWNER_FATFS, SD_OWNER_MSC } sd_owner_t;

// Call back functions
extern void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]);
extern bool tud_msc_test_unit_ready_cb(uint8_t lun);
extern void tud_msc_capacity_cb(uint8_t lun, uint32_t* block_count, uint16_t* block_size);
extern int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize);
extern int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize);
extern void tud_msc_write10_complete_cb(uint8_t lun);
extern bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject);
extern int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize);

// User control functions
extern void enable_usb_msc(void);
extern void disable_usb_msc(void);
extern bool is_usb_msc_ejected(void);
extern bool is_usb_msc_in_use(void);
extern sd_owner_t sd_owner(void);
extern void set_sd_owner(sd_owner_t owner);

