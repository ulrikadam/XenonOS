"""Windows-only native harness, also used to generate the simulated preview."""
import ctypes
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig


class Snapshot(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("enable", "control", "base", "pitch", "offset_x", "offset_y",
                 "start_x", "start_y", "width", "height")]


class Config(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in ("base", "width", "height", "pitch", "bytes")]


def snapshot(width=640, height=480, pitch=640):
    return Snapshot(1, 2, 0x1e000000, pitch, 0, 0, 0, 0, width, height)


class CrashFrame(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("vector", "pir", "srr0_high", "srr0", "srr1_high", "srr1",
                 "dar_high", "dar", "dsisr", "lr", "ctr", "r1", "r3", "r4", "r0",
                 "nesting", "last_vector")]


class PadState(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("connected", "buttons", "lt", "rt", "lx", "ly", "rx", "ry")]


class FatEntry(ctypes.Structure):
    _fields_ = [("name", ctypes.c_char * 64), ("directory", ctypes.c_uint32),
                ("size", ctypes.c_uint32), ("cluster", ctypes.c_uint32),
                ("attributes", ctypes.c_uint32)]


class Picture(ctypes.Structure):
    """struct xo_image of include/image.h."""
    _fields_ = [("fs", ctypes.c_void_p), ("cluster", ctypes.c_uint32), ("size", ctypes.c_uint32),
                ("width", ctypes.c_uint32), ("height", ctypes.c_uint32), ("bits", ctypes.c_uint32),
                ("top_down", ctypes.c_uint32), ("data_offset", ctypes.c_uint32),
                ("stride", ctypes.c_uint32), ("colors", ctypes.c_uint32),
                ("palette", ctypes.c_uint32 * 256)]


PROGRESS_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32)
class NetCommand(ctypes.Structure):
    """struct xo_net_command of include/net.h."""
    _fields_ = [("length", ctypes.c_uint32), ("text", ctypes.c_ubyte * 128),
                ("sender_mac", ctypes.c_ubyte * 6), ("sender_address", ctypes.c_uint32),
                ("sender_port", ctypes.c_uint32)]


class WifiLink(ctypes.Structure):
    pass


class Wpa(ctypes.Structure):
    _fields_ = [("pmk", ctypes.c_ubyte * 32), ("ptk", ctypes.c_ubyte * 48), ("anonce", ctypes.c_ubyte * 32),
                ("snonce", ctypes.c_ubyte * 32), ("access_point", ctypes.c_ubyte * 6),
                ("station", ctypes.c_ubyte * 6), ("replay", ctypes.c_ubyte * 8), ("offer", ctypes.c_ubyte * 22),
                ("group_key", ctypes.c_ubyte * 32), ("group_key_bytes", ctypes.c_uint32),
                ("group_key_index", ctypes.c_uint32), ("have_ptk", ctypes.c_uint32), ("done", ctypes.c_uint32)]


class WifiNetwork(ctypes.Structure):
    _fields_ = [("channel", ctypes.c_uint32), ("signal", ctypes.c_uint32), ("security", ctypes.c_uint32),
                ("name_bytes", ctypes.c_uint32), ("name", ctypes.c_ubyte * 32), ("joinable", ctypes.c_uint32)]


class WifiJoin(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("code", ctypes.c_uint32), ("answered", ctypes.c_uint32),
                ("status", ctypes.c_uint32), ("capability", ctypes.c_uint32), ("identifier", ctypes.c_uint32),
                ("events", ctypes.c_uint32), ("event", ctypes.c_uint32 * 8), ("frames", ctypes.c_uint32),
                ("frame_bytes", ctypes.c_uint32), ("ethertype", ctypes.c_uint32), ("eapol", ctypes.c_uint32),
                ("eapol_type", ctypes.c_uint32), ("key_info", ctypes.c_uint32),
                ("key_data_bytes", ctypes.c_uint32), ("left", ctypes.c_uint32), ("left_result", ctypes.c_uint32)]


class WifiScan(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("stage", ctypes.c_uint32), ("code", ctypes.c_uint32),
                ("info", ctypes.c_uint32), ("hardware", ctypes.c_uint32), ("version", ctypes.c_uint32),
                ("region", ctypes.c_uint32), ("antennas", ctypes.c_uint32), ("release", ctypes.c_uint32),
                ("capabilities", ctypes.c_uint32), ("filter_result", ctypes.c_uint32),
                ("commands", ctypes.c_uint32), ("answer_bytes", ctypes.c_uint32), ("seen", ctypes.c_uint32),
                ("count", ctypes.c_uint32), ("network", WifiNetwork * 32)]


class WifiMessage(ctypes.Structure):
    _fields_ = [("sent", ctypes.c_uint32), ("bytes", ctypes.c_uint32), ("data", ctypes.c_ubyte * 64)]


class WifiProbe(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("code", ctypes.c_uint32), ("state", ctypes.c_uint32),
                ("controller", ctypes.c_uint32), ("port", ctypes.c_uint32), ("started", ctypes.c_uint32),
                ("initialised", ctypes.c_uint32), ("init_result", ctypes.c_uint32),
                ("messages", ctypes.c_uint32), ("message", WifiMessage * 14)]


class Command(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_uint32), ("buttons", ctypes.c_uint32), ("milliseconds", ctypes.c_uint32),
                ("id", ctypes.c_uint32)]


WRITE_SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)


class MenuInfo(ctypes.Structure):
    _fields_ = [("selftest_error", ctypes.c_uint32), ("msr", ctypes.c_uint32),
                ("pir", ctypes.c_uint32), ("video", Config)]


BACKGROUND, CRASH_BACKGROUND = 0x28181000, 0x10105000
PALETTE = (0xffffff00, 0xe5c94b00, 0x80d98000, 0x5050ff00, 0x40b0ff00, 0xb0a09000)
WHITE, TITLE, GREEN, RED, AMBER, GREY = range(6)
EXPORTS = {
    "xo_video_validate": (ctypes.c_uint32, [ctypes.POINTER(Snapshot), ctypes.POINTER(Config)]),
    "xo_video_offset": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_video_check": (ctypes.c_uint32, [ctypes.POINTER(Config), ctypes.c_uint32]),
    "xo_console_init": (ctypes.c_uint32, [ctypes.POINTER(Config), ctypes.POINTER(ctypes.c_uint32),
                                          ctypes.c_uint32, ctypes.c_uint32]),
    "xo_console_cols": (ctypes.c_uint32, []),
    "xo_console_rows": (ctypes.c_uint32, []),
    "xo_console_color": (None, [ctypes.c_uint32]),
    "xo_console_putc": (None, [ctypes.c_char]),
    "xo_console_puts": (None, [ctypes.c_char_p]),
    "xo_console_hex": (None, [ctypes.c_uint32]),
    "xo_console_dec": (None, [ctypes.c_uint32]),
    "xo_console_status": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_console_peek": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_console_take_dirty": (ctypes.c_uint32, []),
    "xo_screen_boot": (None, [ctypes.c_uint32, ctypes.POINTER(Config), ctypes.c_uint32, ctypes.c_uint32]),
    "xo_screen_status": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_screen_pad_buttons": (None, [ctypes.c_uint32]),
    "xo_pad_decode": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_usb_poll_pad": (ctypes.c_uint32, []),
    "xo_usb_pad": (ctypes.c_void_p, []),
    "xo_usb_pad_led": (None, []),
    "xo_console_home": (None, []),
    "xo_console_clear_below": (None, []),
    "xo_menu_start": (None, [ctypes.c_void_p]),
    "xo_menu_input": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_menu_screen": (ctypes.c_uint32, []),
    "xo_menu_selection": (ctypes.c_uint32, []),
    "xo_smc_power_off": (ctypes.c_uint32, []),
    "xo_smc_sensors": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32)]),
    "xo_usb_storage_generation": (ctypes.c_uint32, []),
    "xo_usb_storage_blocks": (ctypes.c_uint32, []),
    "xo_usb_storage_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_fat_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_fat_list": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                                      ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_fat_read": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                      ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_files_open": (None, []),
    "xo_files_input": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_test_fat_bytes": (ctypes.c_uint32, []),
    "xo_console_goto": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_app_load": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_app_find": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_app_is_program": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_files_selected": (ctypes.c_void_p, []),
    "xo_files_directory": (ctypes.c_uint32, []),
    "xo_files_resume": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_volume": (ctypes.c_void_p, [ctypes.c_void_p]),
    "xo_test_app_window": (ctypes.c_void_p, []),
    "xo_test_flush_calls": (ctypes.c_uint32, []),
    "xo_console_hold": (None, [ctypes.c_uint32]),
    "xo_gfx_begin": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_gfx_stop": (None, []),
    "xo_gfx_active": (ctypes.c_uint32, []),
    "xo_gfx_clear": (None, [ctypes.c_uint32]),
    "xo_gfx_fill": (None, [ctypes.c_uint32] * 5),
    "xo_gfx_blit": (None, [ctypes.c_uint32] * 4 + [ctypes.c_void_p]),
    "xo_gfx_text": (None, [ctypes.c_uint32] * 5 + [ctypes.c_char_p]),
    "xo_gfx_dirty": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_sound_start": (ctypes.c_uint32, []),
    "xo_sound_note": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_sound_stop": (None, []),
    "xo_sound_busy": (ctypes.c_uint32, []),
    "xo_sound_pump": (None, []),
    "xo_sound_position": (ctypes.c_uint32, []),
    "xo_test_sound_buffer": (ctypes.c_void_p, []),
    "xo_test_sound_table": (ctypes.c_void_p, []),
    "xo_image_is_bmp": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_image_open": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_image_row": (ctypes.c_uint32, [ctypes.c_void_p] + [ctypes.c_uint32] * 4 + [ctypes.c_void_p]),
    "xo_image_load": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_image_show": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_files_after_picture": (None, [ctypes.c_uint32]),
    "xo_fat_file_sector": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_fat_forget": (None, [ctypes.c_void_p]),
    "xo_save_name": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_void_p]),
    "xo_save_read": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p,
                                       ctypes.c_uint32, ctypes.c_void_p]),
    "xo_save_write": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p,
                                        ctypes.c_uint32, ctypes.c_void_p]),
    "xo_usb_storage_write": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_disk_write": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_enet_start": (ctypes.c_uint32, []),
    "xo_enet_started": (ctypes.c_uint32, []),
    "xo_enet_mac": (ctypes.c_void_p, []),
    "xo_enet_mac_is_real": (ctypes.c_uint32, []),
    "xo_enet_link": (ctypes.c_uint32, []),
    "xo_enet_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_enet_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_net_configure": (None, [ctypes.c_char_p]),
    "xo_net_input": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                       ctypes.c_void_p]),
    "xo_net_broadcast": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                           ctypes.c_uint32]),
    "xo_netlog_reset": (None, []),
    "xo_netlog_char": (None, [ctypes.c_char]),
    "xo_netlog_line": (None, [ctypes.c_char_p]),
    "xo_netlog_take": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_netlog_dropped": (ctypes.c_uint32, []),
    "xo_command_parse": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_netlog_usb_line": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                             ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_console_tap": (None, [ctypes.c_void_p]),
    "xo_test_enet_memory": (ctypes.c_void_p, []),
    "xo_usb_descriptors": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p,
                                             ctypes.c_void_p]),
    "xo_wifi_probe": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_wifi_report": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_wpa_start": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                            ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_wpa_input": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p,
                                       ctypes.c_void_p]),
    "xo_wpa_pairwise_key": (ctypes.c_void_p, [ctypes.c_void_p]),
    "xo_wpa_forget": (None, [ctypes.c_void_p]),
    "xo_keyboard_open": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_keyboard_input": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_keyboard_text": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_keyboard_length": (ctypes.c_uint32, []),
    "xo_keyboard_close": (None, []),
    "xo_menu_private": (ctypes.c_uint32, []),
    "xo_sha1_start": (None, [ctypes.c_void_p]),
    "xo_sha1_add": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_sha1_finish": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_hmac_sha1": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p,
                            ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_pbkdf2_sha1": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                              ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_wpa_prf": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32,
                          ctypes.c_void_p, ctypes.c_uint32]),
    "xo_aes128_key": (None, [ctypes.c_void_p, ctypes.c_char_p]),
    "xo_aes128_encrypt": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_aes128_decrypt": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_aes_wrap": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_aes_unwrap": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_crypto_selftest": (ctypes.c_uint32, []),
    "xo_wifi_scan": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_wifi_scan_page": (ctypes.c_uint32, []),
    "xo_wifi_listed": (ctypes.c_uint32, []),
    "xo_wifi_list_draw": (None, [ctypes.c_uint32]),
    "xo_wifi_forget": (None, []),
    "xo_wifi_join": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifi_join_page": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_wifi_connect": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifi_connect_page": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_wifi_online": (ctypes.c_uint32, []),
    "xo_wifi_kept": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_wifi_connect_key": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_wifi_auto": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifistore_count": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_wifistore_find": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                            ctypes.c_void_p]),
    "xo_wifistore_put": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                           ctypes.c_char_p]),
    "xo_wifistore_clear": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_smp_start": (None, []),
    "xo_smp_entry": (None, [ctypes.c_uint32]),
    "xo_smp_step": (None, [ctypes.c_uint32]),
    "xo_smp_busy": (ctypes.c_uint32, []),
    "xo_spread_fill": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_spread_copy": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_spread_limit": (None, [ctypes.c_uint32]),
    "xo_spread_last": (ctypes.c_uint32, []),
    "xo_video_printable": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_ask": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smp_asked": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smp_answer": (None, [ctypes.c_uint32]),
    "xo_smp_ask_stop": (None, [ctypes.c_uint32]),
    "xo_smp_ask_hook": (None, [ctypes.c_void_p]),
    "xo_smp_jobs": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_last_ms": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_run": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_smp_run_on": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_smp_wait": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32]),
    "xo_wifi_key_thread": (ctypes.c_uint32, []),
    "xo_wifi_key_ms": (ctypes.c_uint32, []),
    "xo_smp_arrive": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_alive": (ctypes.c_uint32, []),
    "xo_smp_beats": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_work": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_post": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_smp_done": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_wpa_start_key": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p,
                                ctypes.c_char_p, ctypes.c_char_p]),
    "xo_wifi_service": (None, [ctypes.c_void_p]),
    "xo_wifi_log": (None, []),
    "xo_wifi_watch": (None, []),
    "xo_wifi_counters": (None, [ctypes.c_void_p]),
    "xo_wifi_disconnect": (None, []),
    "xo_netlog_peek": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_list_row": (ctypes.c_uint32, []),
    "xo_usb_wifi_open": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_usb_wifi_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_usb_wifi_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_wifi_data_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_usb_wifi_data_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_wifi_data_poll": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_net_direct": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_net_is_local": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_net_answer": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dhcp_build": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_dhcp_parse": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_void_p]),
    "xo_netlog_listener": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_netlog_direct": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_test_pool": (ctypes.c_void_p, []),
    "xo_test_sync_calls": (ctypes.c_uint32, []),
    "xo_screen_crash": (ctypes.c_uint32, [ctypes.POINTER(CrashFrame), ctypes.POINTER(Config),
                                          ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32]),
    "xo_usb_probe": (ctypes.c_uint32, []),
    "xo_usb_start": (ctypes.c_uint32, []),
    "xo_usb_poll": (None, []),
    "xo_test_set_hooks": (None, [ctypes.c_void_p] * 3),
    "xo_test_set_hooks8": (None, [ctypes.c_void_p] * 2),
    "xo_launcher_show": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_launcher_forget": (None, []),
    "xo_launcher_panel": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p,
                                 ctypes.POINTER(ctypes.c_char_p), ctypes.c_uint32, ctypes.c_uint32]),
    "xo_gfx_touch_all": (None, []),
    "xo_smp_rest_set": (None, [ctypes.c_uint32]),
    "xo_smp_rest_on": (ctypes.c_uint32, []),
    "xo_smp_rest_main": (None, []),
    "xo_dvd_probe": (ctypes.c_uint32, []),
    "xo_dvd_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_dvd_report": (ctypes.c_void_p, []),
    "xo_iso_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_iso_sectors": (ctypes.c_uint32, []),
    "xo_iso_wide": (ctypes.c_uint32, []),
    "xo_disk_select": (None, [ctypes.c_uint32]),
    "xo_disk_on_disc": (ctypes.c_uint32, []),
    "xo_files_open_disc": (None, []),
}
READ_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
DELAY_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32)
_library = None


def load_renderer():
    """Compile the real video, console and screen code for Windows x64."""
    global _library
    if _library is not None:
        return _library
    zig = find_zig()
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    objects = []
    for name in ("video", "console", "screen", "usb", "pad", "menu", "smc", "fat", "disk", "files", "app", "gfx", "sound", "image", "save", "enet", "net", "netlog", "wifi", "wifiscan", "crypto", "keyboard", "wpa", "wifistore", "smp", "spread", "dvd", "iso", "launcher",
                 "../tests/host_usb_shim"):
        obj = out / (Path(name).name + ".obj")
        subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                        "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11",
                        "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "include"),
                        "-c", str(ROOT / "kernel" / (name + ".c")), "-o", str(obj)], check=True)
        objects.append(str(obj))
    dll = out / "display.dll"
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                    "/out:" + str(dll), *("/export:" + name for name in EXPORTS), *objects],
                   check=True)
    lib = ctypes.CDLL(str(dll))
    for name, (restype, argtypes) in EXPORTS.items():
        getattr(lib, name).restype = restype
        getattr(lib, name).argtypes = argtypes
    _library = lib
    return lib


def untile(config, buf):
    """Rows of raw pixel words in screen order, via the independent formula."""
    return [[buf[reference_index(x, y, config.pitch)] for x in range(config.width)]
            for y in range(config.height)]


def screen_text(lib):
    """Console contents as text lines; the status row is the last one."""
    rows, cols = lib.xo_console_rows(), lib.xo_console_cols()
    return ["".join(chr(lib.xo_console_peek(r, c) & 255) for c in range(cols)).rstrip()
            for r in range(rows + 1)]


def reference_index(x, y, pitch):
    # Independent bit-position formulation of the documented tile layout.
    local = ((x & 3) | ((y & 1) << 2) | ((x & 4) << 1)
             | ((x & 8) << 1) | (((x >> 4) ^ (y >> 3)) & 1) << 5
             | ((y & 2) << 5) | ((y & 4) << 5) | ((y & 8) << 5) | ((y & 16) << 5))
    return ((y // 32) * (pitch // 32) + x // 32) * 1024 + local


WifiLink._fields_ = [("outcome", ctypes.c_uint32), ("code", ctypes.c_uint32), ("join", WifiJoin),
                     ("first", ctypes.c_uint32), ("second", ctypes.c_uint32), ("third", ctypes.c_uint32),
                     ("fourth", ctypes.c_uint32), ("keys", ctypes.c_uint32),
                     ("pairwise_result", ctypes.c_uint32), ("group_result", ctypes.c_uint32),
                     ("frames_after", ctypes.c_uint32), ("dhcp", ctypes.c_uint32),
                     ("address", ctypes.c_uint32), ("mask", ctypes.c_uint32), ("router", ctypes.c_uint32),
                     ("lease_seconds", ctypes.c_uint32), ("arps", ctypes.c_uint32), ("pings", ctypes.c_uint32),
                     ("kept", ctypes.c_uint32)]
