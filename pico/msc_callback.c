/*
 *   msc_callback.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <string.h>
#include "tusb.h"
#include "ff.h"
#include "diskio.h"
#include "serial.h"
#include "tony_io.h"
#include "file_handler.h"
#include "msc_callback.h"

//
// Bridge for TinyUSB MSC to no-OS-FatFS-SD driver
//
// Warning: 
// The buffer must be a multiple of 512 bytes because the offset is being ignored.
//

// Local
static volatile sd_owner_t g_sd_owner = SD_OWNER_NONE;
static volatile uint32_t g_last_access_ms = 0;
static volatile bool g_msc_present = false;
static volatile bool g_media_changed = false; // to return UNIT ATTENTION once after msc activated

static inline void set_not_present(uint8_t lun) {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00); // MEDIUM NOT PRESENT
}

// --- Control function ---

// Start MSC mode 
// The card is initialized here via disk_initialize(), so MSC works
// even if the card has never been mounted by FatFs (e.g. no partition table).
void enable_usb_msc(void) {
    if (g_sd_owner == SD_OWNER_MSC && g_msc_present) return; // Already enabled
    if (g_sd_owner == SD_OWNER_FATFS) {
        unmount_SD();                       // Unmount the local FatFS before enabling MSC mode
        disk_ioctl(0, CTRL_SYNC, NULL);     // Ensure all writes are completed before switching to MSC mode
    }
    g_sd_owner = SD_OWNER_MSC;
    disk_initialize(0);                     // This calls sd_init_driver() also
    g_media_changed = true;
    g_msc_present = true;                   // Windows will then poll and recognize it
    led_on(true);                           // using UNCAL led to indicate MSC mode
}

static void pump_usb(uint32_t ms) {
    absolute_time_t until = make_timeout_time_ms(ms);
    while (!time_reached(until)) tud_task();
}

// Exit MSC mode
void disable_usb_msc(void) {
    if (g_sd_owner != SD_OWNER_MSC) return; // Already disabled
    g_sd_owner = SD_OWNER_FATFS;
    g_msc_present = false;                  // Display to the host without media
    led_on(false);                          // MSC mode LED OFF
    pump_usb(1500);                         // Wait for 1.5 seconds to ensure the host recognizes the disconnection 
    disk_ioctl(0, CTRL_SYNC, NULL);         // Ensure all writes are completed before switching back to FatFS
    g_sd_owner = SD_OWNER_NONE;             // Reset the owner to none
    sleep_while_tusb(100);                   // Wait for 100ms to ensure the access LED timer is reset
    // Now local FatFS can be mounted
}

// Checking the current owner of the SD card
sd_owner_t sd_owner(void) {
    return (g_sd_owner);
}

void set_sd_owner(sd_owner_t owner) {
    g_sd_owner = owner;
}

// is ejected?
bool is_usb_msc_ejected(){
    if (g_sd_owner != SD_OWNER_MSC){    // To begin with, the owner is not MSC
        return true;                    //  so msc is ejected
    }
    return (!g_msc_present);            // in msc mode, and ejected
}

// is msc in use?
bool is_usb_msc_in_use(){
    if (g_sd_owner != SD_OWNER_MSC){    // The owner is not msc
        return false;                   //  so msc is not in use
    }
    // Ejected ?
    if (is_usb_msc_ejected()){
        return false;
    }
    // recently accessed?
    return (to_ms_since_boot(get_absolute_time()) - g_last_access_ms) < 3000;
}

// --- TinyUSB MSC call back functions ---

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void) lun;
    
    memcpy(vendor_id,   "Tony    ", 8);
    memcpy(product_id,  "SD Card         ", 16);
    memcpy(product_rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    if (!g_msc_present) {   // when MSC is disabled
        set_not_present(lun);
        return false;
    }
    if (g_media_changed) {
        g_media_changed = false;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00);
        return false;               // will become true in the next poll
    }
    DSTATUS status = disk_status(0);
    if (status & STA_NOINIT) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x01); // BECOMING READY
        return false;
    }
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t* block_count, uint16_t* block_size) {
    DWORD sectors = 0;
    (void) lun;
    if (g_msc_present && disk_ioctl(0, GET_SECTOR_COUNT, &sectors) == RES_OK) {
        *block_count = sectors;
    } else {
        *block_count = 0;
    }
    *block_size = 512;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    (void) offset;
    g_last_access_ms = to_ms_since_boot(get_absolute_time());
    blink_led(); // Blink MSC access LED
    if (!g_msc_present) { set_not_present(lun); return -1; }
    lba += offset / 512;    // Slightly defensive
    DRESULT r = disk_read(0, buffer, lba, bufsize / 512);
    return (r == RES_OK) ? (int32_t)bufsize : -1;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    (void) offset;
    g_last_access_ms = to_ms_since_boot(get_absolute_time());
    blink_led(); // Blink MSC access LED
    if (!g_msc_present) { set_not_present(lun); return -1; }
    lba += offset / 512;    // Slightly defensive
    DRESULT r = disk_write(0, buffer, lba, bufsize / 512);
    return (r == RES_OK) ? (int32_t)bufsize : -1;
}

void tud_msc_write10_complete_cb(uint8_t lun) {
    (void) lun;

    if (g_msc_present) {
        disk_ioctl(0, CTRL_SYNC, NULL); 
    }
}

// Supports Windows "Eject"
bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject) {
    (void) lun;
    (void) power_condition;

    if (load_eject && !start) {
        disk_ioctl(0, CTRL_SYNC, NULL);
        g_msc_present = false;      // Ejected by Host
        led_on(false);              // MSC mode LED OFF
    }
    return true;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize) {
    (void) scsi_cmd;
    (void) buffer;
    (void) bufsize;
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
    return -1;
}
