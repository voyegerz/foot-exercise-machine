#include <Arduino.h>
#include <TFT_eSPI.h>
#include <lvgl.h>
#include <esp_now.h>
#include <WiFi.h>
#include <EEPROM.h>
#include "../../include/common.h"

// --- Hardware ---
TFT_eSPI tft = TFT_eSPI();

// --- Configuration ---
uint8_t machineAddress[] = {0xC0, 0xCD, 0xD6, 0x85, 0x44, 0xBC};
#define EEPROM_SIZE 64
#define CALIBRATION_MAGIC 0x55

// --- State ---
ControllerMessage currentSettings;
MachineMessage machineStatus;

// --- LVGL Objects ---
lv_obj_t * scr_homing;
lv_obj_t * scr_clp;
lv_obj_t * scr_type;
lv_obj_t * scr_mas;
lv_obj_t * scr_irts;
lv_obj_t * scr_nocs;
lv_obj_t * scr_summary;
lv_obj_t * scr_running;

// Widgets to update
lv_obj_t * meter_homing;
lv_meter_indicator_t * needle_homing_act;
lv_obj_t * lbl_homing_val;

lv_obj_t * meter_clp;
lv_meter_indicator_t * needle_clp_act;
lv_obj_t * lbl_clp_val;

lv_obj_t * lbl_mas_val;
lv_obj_t * lbl_irts_val;
lv_obj_t * lbl_nocs_val;
lv_obj_t * lbl_summ_type;
lv_obj_t * lbl_summ_mas;
lv_obj_t * lbl_summ_irts;
lv_obj_t * lbl_summ_nocs;
lv_obj_t * bar_progress;
lv_obj_t * lbl_run_cycle;
lv_obj_t * lbl_run_status;
lv_obj_t * btn_pause_label;

// --- Helper to create the Angle Meter ---
void create_angle_meter(lv_obj_t * parent, lv_obj_t ** meter_out, lv_meter_indicator_t ** needle_act) {
    *meter_out = lv_meter_create(parent);
    lv_obj_set_size(*meter_out, 230, 230); // Large to fill center
    lv_obj_align(*meter_out, LV_ALIGN_TOP_MID, 0, 10);

    // Remove outer border - keeping commented as requested for visual ref if needed
    // lv_obj_remove_style(*meter_out, NULL, LV_PART_MAIN | LV_STATE_ANY);

    // Scale: Sector shape (Fan)
    lv_meter_scale_t * scale = lv_meter_add_scale(*meter_out);
    
    // Angle Range: 220 to 320 degrees (Total 100 degrees width)
    // Value Range: -40 to 40
    lv_meter_set_scale_range(*meter_out, scale, -40, 40, 100, 220); 
    
    // Ticks
    lv_meter_set_scale_ticks(*meter_out, scale, 33, 1, 5, lv_palette_main(LV_PALETTE_GREY));
    lv_meter_set_scale_major_ticks(*meter_out, scale, 4, 1, 15, lv_color_black(), 15);
    
    // Apply smaller font to meter tick labels using object style
    lv_obj_set_style_text_font(*meter_out, &lv_font_montserrat_8, LV_PART_TICKS); // Using 12 as 8 might be too small/unavailable

    // Single Active Needle (Black)
    *needle_act = lv_meter_add_needle_line(*meter_out, scale, 2, lv_color_black(), -5); 
    lv_meter_set_indicator_value(*meter_out, *needle_act, 0);
}

// --- Communication ---
void sendCommand(CommandType cmd, float val = 0.0) {
    currentSettings.command = cmd;
    currentSettings.moveVal = val;
    esp_now_send(machineAddress, (uint8_t *) &currentSettings, sizeof(ControllerMessage));
}

// --- Navigation Helpers ---
void show_screen(lv_obj_t * screen) {
    lv_scr_load(screen);
}

// Helper to create a back button with title
void create_back_btn(lv_obj_t * parent, lv_obj_t * target_screen, const char * title_text) {
    lv_obj_t * btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 40, 30);
    lv_obj_align(btn, LV_ALIGN_TOP_LEFT, 5, 5);
    lv_label_set_text(lv_label_create(btn), LV_SYMBOL_LEFT);
    lv_obj_add_event_cb(btn, [](lv_event_t * e){
        lv_obj_t * target = (lv_obj_t *)lv_event_get_user_data(e);
        show_screen(target);
    }, LV_EVENT_CLICKED, target_screen);

    lv_obj_t * lbl = lv_label_create(parent);
    lv_label_set_text(lbl, title_text);
    lv_obj_set_style_text_decor(lbl, LV_TEXT_DECOR_UNDERLINE, 0); 
    lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, 55, 10);
}

// --- Event Callbacks ---
static void evt_jog_rel(lv_event_t * e) {
    float val = *(float*)lv_event_get_user_data(e);
    sendCommand(CMD_MOVE_REL, val);
}

static void evt_set_home(lv_event_t * e) {
    sendCommand(CMD_SET_HOME);
    show_screen(scr_clp);
}

static void evt_set_clp(lv_event_t * e) {
    sendCommand(CMD_SET_CLP);
    show_screen(scr_type);
}

static void evt_type_sel(lv_event_t * e) {
    ExerciseType type = (ExerciseType)(intptr_t)lv_event_get_user_data(e);
    currentSettings.exerciseType = type;
    show_screen(scr_mas);
}

static void evt_val_change(lv_event_t * e) {
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    
    // Determine which screen we are on to update correct value
    if (lv_scr_act() == scr_mas) {
        currentSettings.masAngle += delta;
        if (currentSettings.masAngle < 5) currentSettings.masAngle = 5;
        lv_label_set_text_fmt(lbl_mas_val, "%d deg", currentSettings.masAngle);
    } else if (lv_scr_act() == scr_irts) {
        currentSettings.irtsTime += delta;
        if (currentSettings.irtsTime < 1) currentSettings.irtsTime = 1;
        lv_label_set_text_fmt(lbl_irts_val, "%d sec", currentSettings.irtsTime);
    } else if (lv_scr_act() == scr_nocs) {
        currentSettings.nocsCycles += delta;
        if (currentSettings.nocsCycles < 1) currentSettings.nocsCycles = 1;
        lv_label_set_text_fmt(lbl_nocs_val, "%d", currentSettings.nocsCycles);
    }
}

static void evt_next_scr(lv_event_t * e) {
    lv_obj_t * next_scr = (lv_obj_t *)lv_event_get_user_data(e);
    show_screen(next_scr);
}

static void evt_update_summary(lv_event_t * e) {
    lv_label_set_text(lbl_summ_type, currentSettings.exerciseType == EXERCISE_PLANTER_FLEXION ? "Type: Planter" : "Type: Dorsi");
    lv_label_set_text_fmt(lbl_summ_mas, "MAS: %d deg", currentSettings.masAngle);
    lv_label_set_text_fmt(lbl_summ_irts, "IRTS: %d sec", currentSettings.irtsTime);
    lv_label_set_text_fmt(lbl_summ_nocs, "NOCS: %d", currentSettings.nocsCycles);
    show_screen(scr_summary);
}

static void evt_start_run(lv_event_t * e) {
    sendCommand(CMD_START_CYCLE);
    show_screen(scr_running);
}

static void evt_stop_run(lv_event_t * e) {
    sendCommand(CMD_STOP);
    show_screen(scr_homing);
}

static void evt_pause_run(lv_event_t * e) {
    // We toggle locally for UI, but machine handles logic
    if (machineStatus.state == STATE_RUNNING) {
        sendCommand(CMD_PAUSE);
        lv_label_set_text(btn_pause_label, "RESUME");
    } else if (machineStatus.state == STATE_PAUSED) {
        sendCommand(CMD_RESUME);
        lv_label_set_text(btn_pause_label, "PAUSE");
    } else if (machineStatus.state == STATE_COMPLETED) {
        // Go back to CLP
        sendCommand(CMD_STOP);
        show_screen(scr_clp);
    }
}

// --- UI Creation ---
void create_ui() {
    // Styles
    static lv_style_t style_btn;
    lv_style_init(&style_btn);
    lv_style_set_text_font(&style_btn, &lv_font_montserrat_14);

    // Jog Value Constants
    static float val_c_p5 = 5.0;
    static float val_c_m5 = -5.0;
    static float val_f_p1 = 1.0;
    static float val_f_m1 = -1.0;

    // 1. Homing Screen
    scr_homing = lv_obj_create(NULL);
    lv_obj_t * lbl = lv_label_create(scr_homing);
    lv_label_set_text(lbl, "HOMING");
    lv_obj_set_style_text_decor(lbl, LV_TEXT_DECOR_UNDERLINE, 0); 
    lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, 10, 5);

    create_angle_meter(scr_homing, &meter_homing, &needle_homing_act);
    
    lbl_homing_val = lv_label_create(scr_homing);
    lv_label_set_text(lbl_homing_val, "Angle Pos: 0.0 deg");
    lv_obj_align(lbl_homing_val, LV_ALIGN_CENTER, 0, 60);

    // Jog Controls
    // Left Side: C- (Top), F- (Bottom)
    lv_obj_t * btn = lv_btn_create(scr_homing);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_LEFT_MID, 5, -30);
    lv_label_set_text(lv_label_create(btn), "C-");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_c_m5);

    btn = lv_btn_create(scr_homing);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_LEFT_MID, 5, 30);
    lv_label_set_text(lv_label_create(btn), "F-");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_f_m1);

    // Right Side: C+ (Top), F+ (Bottom)
    btn = lv_btn_create(scr_homing);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -5, -30);
    lv_label_set_text(lv_label_create(btn), "C+");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_c_p5);

    btn = lv_btn_create(scr_homing);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -5, 30);
    lv_label_set_text(lv_label_create(btn), "F+");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_f_p1);

    // Set Home Button (Bottom Right)
    btn = lv_btn_create(scr_homing);
    lv_obj_set_size(btn, 100, 40);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_RIGHT, -10, -10);
    lv_label_set_text(lv_label_create(btn), "SET HOME");
    lv_obj_add_event_cb(btn, evt_set_home, LV_EVENT_CLICKED, NULL);

    // Auto Home Button (Bottom Left)
    btn = lv_btn_create(scr_homing);
    lv_obj_set_size(btn, 100, 40);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_LEFT, 10, -10);
    lv_label_set_text(lv_label_create(btn), "AUTO HOME");
    lv_obj_add_event_cb(btn, [](lv_event_t * e){
        sendCommand(CMD_AUTO_HOME);
    }, LV_EVENT_CLICKED, NULL);


    // 2. CLP Screen
    scr_clp = lv_obj_create(NULL);
    create_back_btn(scr_clp, scr_homing, "SET CLP");

    create_angle_meter(scr_clp, &meter_clp, &needle_clp_act);
    
    lbl_clp_val = lv_label_create(scr_clp);
    lv_label_set_text(lbl_clp_val, "Angle Pos: 0.0 deg");
    lv_obj_align(lbl_clp_val, LV_ALIGN_CENTER, 0, 60);

    // Left Side
    btn = lv_btn_create(scr_clp);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_LEFT_MID, 5, -30);
    lv_label_set_text(lv_label_create(btn), "C-");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_c_m5);

    btn = lv_btn_create(scr_clp);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_LEFT_MID, 5, 30);
    lv_label_set_text(lv_label_create(btn), "F-");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_f_m1);

    // Right Side
    btn = lv_btn_create(scr_clp);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -5, -30);
    lv_label_set_text(lv_label_create(btn), "C+");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_c_p5);

    btn = lv_btn_create(scr_clp);
    lv_obj_set_size(btn, 65, 50);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -5, 30);
    lv_label_set_text(lv_label_create(btn), "F+");
    lv_obj_add_event_cb(btn, evt_jog_rel, LV_EVENT_CLICKED, &val_f_p1);

    // Set CLP Button (Bottom Right)
    btn = lv_btn_create(scr_clp);
    lv_obj_set_size(btn, 100, 40);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_RIGHT, -10, -10);
    lv_label_set_text(lv_label_create(btn), "SET CLP");
    lv_obj_add_event_cb(btn, evt_set_clp, LV_EVENT_CLICKED, NULL);


    // 3. Type Screen
    scr_type = lv_obj_create(NULL);
    create_back_btn(scr_type, scr_clp, "SELECT EXERCISE TYPE");

    // Horizontal Layout for Type Selection
    btn = lv_btn_create(scr_type);
    lv_obj_set_size(btn, 140, 80);
    lv_obj_align(btn, LV_ALIGN_LEFT_MID, 10, 0); // Left
    lv_label_set_text(lv_label_create(btn), "Planter Flexion\n(Push Out)");
    lv_obj_add_event_cb(btn, evt_type_sel, LV_EVENT_CLICKED, (void*)EXERCISE_PLANTER_FLEXION);

    btn = lv_btn_create(scr_type);
    lv_obj_set_size(btn, 140, 80);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -10, 0); // Right
    lv_label_set_text(lv_label_create(btn), "Dorsi Flexion\n(Pull In)");
    lv_obj_add_event_cb(btn, evt_type_sel, LV_EVENT_CLICKED, (void*)EXERCISE_DORSI_FLEXION);


    // 4. MAS Screen
    scr_mas = lv_obj_create(NULL);
    create_back_btn(scr_mas, scr_type, "MOVEMENT ANGLE SELECTION");

    lbl_mas_val = lv_label_create(scr_mas);
    lv_label_set_text(lbl_mas_val, "15 deg");
    lv_obj_set_style_text_font(lbl_mas_val, &lv_font_montserrat_28, 0);
    lv_obj_align(lbl_mas_val, LV_ALIGN_CENTER, 0, -20);
    currentSettings.masAngle = 15;

    btn = lv_btn_create(scr_mas);
    lv_obj_align(btn, LV_ALIGN_CENTER, -60, 40);
    lv_label_set_text(lv_label_create(btn), "-");
    lv_obj_add_event_cb(btn, evt_val_change, LV_EVENT_CLICKED, (void*)-5);

    btn = lv_btn_create(scr_mas);
    lv_obj_align(btn, LV_ALIGN_CENTER, 60, 40);
    lv_label_set_text(lv_label_create(btn), "+");
    lv_obj_add_event_cb(btn, evt_val_change, LV_EVENT_CLICKED, (void*)5);

    btn = lv_btn_create(scr_mas);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_label_set_text(lv_label_create(btn), "NEXT");
    // Explicitly use lambda to avoid invalid pointer issues in callback if any
    lv_obj_add_event_cb(btn, [](lv_event_t* e){
        show_screen(scr_irts);
    }, LV_EVENT_CLICKED, NULL);


    // 5. IRTS Screen
    scr_irts = lv_obj_create(NULL);
    create_back_btn(scr_irts, scr_mas, "INTERVAL RELAX TIME SELECTION");

    lbl_irts_val = lv_label_create(scr_irts);
    lv_label_set_text(lbl_irts_val, "2 sec");
    lv_obj_set_style_text_font(lbl_irts_val, &lv_font_montserrat_28, 0);
    lv_obj_align(lbl_irts_val, LV_ALIGN_CENTER, 0, -20);
    currentSettings.irtsTime = 2;

    btn = lv_btn_create(scr_irts);
    lv_obj_align(btn, LV_ALIGN_CENTER, -60, 40);
    lv_label_set_text(lv_label_create(btn), "-");
    lv_obj_add_event_cb(btn, evt_val_change, LV_EVENT_CLICKED, (void*)-1);

    btn = lv_btn_create(scr_irts);
    lv_obj_align(btn, LV_ALIGN_CENTER, 60, 40);
    lv_label_set_text(lv_label_create(btn), "+");
    lv_obj_add_event_cb(btn, evt_val_change, LV_EVENT_CLICKED, (void*)1);

    btn = lv_btn_create(scr_irts);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_label_set_text(lv_label_create(btn), "NEXT");
    lv_obj_add_event_cb(btn, [](lv_event_t* e){
        show_screen(scr_nocs);
    }, LV_EVENT_CLICKED, NULL);


    // 6. NOCS Screen
    scr_nocs = lv_obj_create(NULL);
    create_back_btn(scr_nocs, scr_irts, "NO. OF CYCLE SELECTION");

    lbl_nocs_val = lv_label_create(scr_nocs);
    lv_label_set_text(lbl_nocs_val, "10");
    lv_obj_set_style_text_font(lbl_nocs_val, &lv_font_montserrat_28, 0);
    lv_obj_align(lbl_nocs_val, LV_ALIGN_CENTER, 0, -20);
    currentSettings.nocsCycles = 10;

    btn = lv_btn_create(scr_nocs);
    lv_obj_align(btn, LV_ALIGN_CENTER, -60, 40);
    lv_label_set_text(lv_label_create(btn), "-");
    lv_obj_add_event_cb(btn, evt_val_change, LV_EVENT_CLICKED, (void*)-1);

    btn = lv_btn_create(scr_nocs);
    lv_obj_align(btn, LV_ALIGN_CENTER, 60, 40);
    lv_label_set_text(lv_label_create(btn), "+");
    lv_obj_add_event_cb(btn, evt_val_change, LV_EVENT_CLICKED, (void*)1);

    btn = lv_btn_create(scr_nocs);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_label_set_text(lv_label_create(btn), "SUMMARY");
    lv_obj_add_event_cb(btn, evt_update_summary, LV_EVENT_CLICKED, NULL); 


    // 7. Summary Screen
    scr_summary = lv_obj_create(NULL);
    create_back_btn(scr_summary, scr_nocs, "EXERCISE RUN SUMMARY");

    lbl_summ_type = lv_label_create(scr_summary);
    lv_obj_align(lbl_summ_type, LV_ALIGN_TOP_LEFT, 20, 50);
    
    lbl_summ_mas = lv_label_create(scr_summary);
    lv_obj_align(lbl_summ_mas, LV_ALIGN_TOP_LEFT, 20, 80);

    lbl_summ_irts = lv_label_create(scr_summary);
    lv_obj_align(lbl_summ_irts, LV_ALIGN_TOP_LEFT, 20, 110);

    lbl_summ_nocs = lv_label_create(scr_summary);
    lv_obj_align(lbl_summ_nocs, LV_ALIGN_TOP_LEFT, 20, 140);

    btn = lv_btn_create(scr_summary);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_label_set_text(lv_label_create(btn), "START EXERCISE");
    lv_obj_add_event_cb(btn, evt_start_run, LV_EVENT_CLICKED, NULL);


    // 8. Running Screen
    scr_running = lv_obj_create(NULL);
    lbl = lv_label_create(scr_running);
    lv_label_set_text(lbl, "EXERCISE RUNNING");
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 10);

    bar_progress = lv_bar_create(scr_running);
    lv_obj_set_size(bar_progress, 200, 20);
    lv_obj_align(bar_progress, LV_ALIGN_CENTER, 0, -20);
    lv_bar_set_range(bar_progress, 0, 100);
    lv_bar_set_value(bar_progress, 0, LV_ANIM_OFF);

    lbl_run_cycle = lv_label_create(scr_running);
    lv_label_set_text(lbl_run_cycle, "Cycles: 0 / 10");
    lv_obj_align(lbl_run_cycle, LV_ALIGN_CENTER, 0, 10);
    
    lbl_run_status = lv_label_create(scr_running);
    lv_label_set_text(lbl_run_status, "Status: Starting...");
    lv_obj_align(lbl_run_status, LV_ALIGN_CENTER, 0, 30);

    btn = lv_btn_create(scr_running);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_LEFT, 20, -20);
    lv_label_set_text(lv_label_create(btn), "STOP");
    lv_obj_add_event_cb(btn, evt_stop_run, LV_EVENT_CLICKED, NULL);

    btn = lv_btn_create(scr_running);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_RIGHT, -20, -20);
    btn_pause_label = lv_label_create(btn);
    lv_label_set_text(btn_pause_label, "PAUSE");
    lv_obj_add_event_cb(btn, evt_pause_run, LV_EVENT_CLICKED, NULL);
}


// --- System ---
void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    uint32_t w = (area->x2 - area->x1 + 1);
    uint32_t h = (area->y2 - area->y1 + 1);
    tft.startWrite();
    tft.setAddrWindow(area->x1, area->y1, w, h);
    tft.pushColors((uint16_t *)&color_p->full, w * h, true);
    tft.endWrite();
    lv_disp_flush_ready(disp);
}

void my_touchpad_read(lv_indev_drv_t * indev_driver, lv_indev_data_t * data) {
    uint16_t touchX, touchY;
    bool touched = tft.getTouch(&touchX, &touchY, 600);
    if (!touched) {
        data->state = LV_INDEV_STATE_REL;
    } else {
        data->state = LV_INDEV_STATE_PR;
        data->point.x = touchX;
        data->point.y = touchY;
    }
}

void OnDataRecv(const uint8_t * mac, const uint8_t *incomingData, int len) {
    if (len != sizeof(MachineMessage)) return;
    memcpy(&machineStatus, incomingData, sizeof(MachineMessage));
    
    // Update Homing / CLP Angle Display
    if (lv_scr_act() == scr_homing) {
        lv_meter_set_indicator_value(meter_homing, needle_homing_act, machineStatus.currentAngle);
        int d_int = (int)machineStatus.currentAngle;
        int d_dec = abs((int)((machineStatus.currentAngle - d_int) * 10));
        lv_label_set_text_fmt(lbl_homing_val, "Angle Pos: %d.%d deg", d_int, d_dec);
    } 
    else if (lv_scr_act() == scr_clp) {
        lv_meter_set_indicator_value(meter_clp, needle_clp_act, machineStatus.currentAngle);
        int d_int = (int)machineStatus.currentAngle;
        int d_dec = abs((int)((machineStatus.currentAngle - d_int) * 10));
        lv_label_set_text_fmt(lbl_clp_val, "Angle Pos: %d.%d deg", d_int, d_dec);
    }
    
    // Update Running Screen
    else if (lv_scr_act() == scr_running) {
        lv_label_set_text_fmt(lbl_run_cycle, "Cycles: %d / %d", machineStatus.currentCycle, machineStatus.totalCycles);
        if (machineStatus.totalCycles > 0) {
            lv_bar_set_value(bar_progress, (machineStatus.currentCycle * 100) / machineStatus.totalCycles, LV_ANIM_ON);
        }
        
        switch(machineStatus.state) {
            case STATE_RUNNING: 
                lv_label_set_text(lbl_run_status, "Status: Running");
                lv_label_set_text(btn_pause_label, "PAUSE");
                break;
            case STATE_PAUSED: 
                lv_label_set_text(lbl_run_status, "Status: Paused"); 
                lv_label_set_text(btn_pause_label, "RESUME");
                break;
            case STATE_COMPLETED: 
                lv_label_set_text(lbl_run_status, "Status: Completed!"); 
                lv_label_set_text(btn_pause_label, "FINISH");
                break;
            default: break;
        }
    }
}

void setup() {
    Serial.begin(115200);
    delay(100);
    Serial.println("\n\n--- STARTUP ---");

    Serial.println("Init TFT...");
    tft.begin();
    tft.setRotation(1); 
    tft.fillScreen(TFT_BLACK);

    Serial.println("Init EEPROM...");
    if (EEPROM.begin(EEPROM_SIZE)) {
        byte magic = EEPROM.readByte(0);
        if (magic == CALIBRATION_MAGIC) {
            Serial.println("Loading calibration...");
            uint16_t calData[5];
            EEPROM.readBytes(1, calData, sizeof(calData));
            tft.setTouch(calData);
        } else {
             Serial.println("No calibration found.");
        }
    }

    Serial.println("Init WiFi...");
    WiFi.mode(WIFI_STA);
    delay(1000); 
    if (esp_now_init() == ESP_OK) {
        esp_now_peer_info_t peerInfo;
        memset(&peerInfo, 0, sizeof(peerInfo));
        memcpy(peerInfo.peer_addr, machineAddress, 6);
        peerInfo.channel = 0;  
        peerInfo.encrypt = false;
        esp_now_add_peer(&peerInfo);
        esp_now_register_recv_cb(OnDataRecv);
    }

    Serial.println("Init LVGL...");
    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_color_t buf[240 * 10];
    lv_disp_draw_buf_init(&draw_buf, buf, NULL, 240 * 10);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = 320;
    disp_drv.ver_res = 240;
    disp_drv.flush_cb = my_disp_flush;
    disp_drv.draw_buf = &draw_buf;
    lv_disp_drv_register(&disp_drv);

    static lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = my_touchpad_read;
    lv_indev_drv_register(&indev_drv);

    Serial.println("Create UI...");
    create_ui();
    show_screen(scr_homing);
    Serial.println("Setup Done.");
}

void loop() {
    lv_timer_handler();
    delay(5);
    static uint32_t last_tick = 0;
    uint32_t now = millis();
    lv_tick_inc(now - last_tick);
    last_tick = now;
}
