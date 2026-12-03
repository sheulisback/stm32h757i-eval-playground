/* Configuration de LVGL. Seuls les réglages différents de ceux par défaut sont ici
 * (voir third_party/lvgl/lv_conf_template.h). */
#ifndef LV_CONF_H
#define LV_CONF_H

/* Couleur : RGB565, comme l'image relue par le LTDC */
#define LV_COLOR_DEPTH            16

/* Mémoire des objets LVGL : tas propre à LVGL, en DTCM */
#define LV_USE_STDLIB_MALLOC      LV_STDLIB_BUILTIN
#define LV_MEM_SIZE               (48U * 1024U)

/* LVGL n'est appelée que par la tâche écran : aucun verrou */
#define LV_USE_OS                 LV_OS_NONE
#define LV_DEF_REFR_PERIOD        33   /* 30 images par seconde au plus */

/* Polices */
#define LV_FONT_MONTSERRAT_14     1
#define LV_FONT_MONTSERRAT_24     1
#define LV_FONT_MONTSERRAT_48     1

/* Éléments d'interface : seulement ceux utilisés (les étapes suivantes en ajouteront) */
#define LV_USE_ANIMIMG            0
#define LV_USE_ARC                1
#define LV_USE_ARCLABEL           0
#define LV_USE_BAR                0
#define LV_USE_BUTTON             1   /* boutons tactiles de la page */
#define LV_USE_BUTTONMATRIX       0
#define LV_USE_CALENDAR           0
#define LV_USE_CANVAS             0
#define LV_USE_CHART              0
#define LV_USE_CHECKBOX           0
#define LV_USE_DROPDOWN           0
#define LV_USE_IMAGEBUTTON        0
#define LV_USE_KEYBOARD           0
#define LV_USE_LED                0
#define LV_USE_LINE               0
#define LV_USE_LIST               0
#define LV_USE_MENU               0
#define LV_USE_MSGBOX             0
#define LV_USE_ROLLER             0
#define LV_USE_SCALE              0
#define LV_USE_SLIDER             0
#define LV_USE_SPAN               0
#define LV_USE_SPINBOX            0
#define LV_USE_SPINNER            0
#define LV_USE_SWITCH             0
#define LV_USE_TABLE              0
#define LV_USE_TABVIEW            0
#define LV_USE_TEXTAREA           0
#define LV_USE_TILEVIEW           0
#define LV_USE_WIN                0
#define LV_USE_THEME_SIMPLE       0
#define LV_USE_THEME_MONO         0
#define LV_USE_GRID               0
#define LV_BUILD_EXAMPLES         0
#define LV_BUILD_DEMOS            0

#endif /* LV_CONF_H */
