/* Console série (USART1, 115200 bauds) : réception, commandes, comptes rendus des tâches. */
#include "app.h"

/* ===== Console =========================================================== */
/* USART1 configurée par console_init() (common/board/console.c), 115200 bauds.
 * Interruption : caractère reçu -> tampon circulaire -> bit NOTIFY_UART au contrôleur.
 * Contrôleur : écho, effacement arrière, exécution de la ligne sur Entrée. */

#define RX_BUFFER_SIZE       64U  /* puissance de 2 */
#define LINE_MAX_LEN         64U

/* Écrit par l'interruption (head), lu par le contrôleur seul (tail). */
static volatile uint8_t rx_buffer[RX_BUFFER_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;

void console_rx_start(void)
{
    USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    USART1->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    HAL_NVIC_SetPriority(USART1_IRQn, IRQ_PRIORITY_KERNEL, 0U);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

void USART1_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t isr = USART1->ISR;

    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
        USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }
    if ((isr & USART_ISR_RXNE_RXFNE) != 0U) {
        uint8_t c = (uint8_t)USART1->RDR; /* la lecture efface le drapeau */
        uint32_t head = rx_head;
        if ((head - rx_tail) < RX_BUFFER_SIZE) { /* tampon plein : caractère perdu */
            rx_buffer[head % RX_BUFFER_SIZE] = c;
            rx_head = head + 1U;
        }
        xTaskNotifyFromISR(controller_handle, NOTIFY_UART, eSetBits, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/* Caractère reçu suivant, ou -1 si le tampon est vide. */
static int console_getc(void)
{
    uint32_t tail = rx_tail;

    if (tail == rx_head) {
        return -1;
    }
    int c = rx_buffer[tail % RX_BUFFER_SIZE];
    rx_tail = tail + 1U;
    return c;
}

/* Ligne en cours de saisie */
static char line[LINE_MAX_LEN];
static unsigned line_len;

static void console_execute(char *text)
{
    char *cmd = strtok(text, " ");
    char *arg = strtok(NULL, " ");

    if (cmd == NULL) {
        return;
    }
    if (strcmp(cmd, "help") == 0) {
        printf("Commandes :\n"
               "  help               cette aide\n"
               "  led <couleur>      verte, orange, rouge ou bleue\n"
               "  start | stop       reprend ou arrete le clignotement\n"
               "  status             etat de la LED\n"
               "  pot                valeur du potentiometre\n"
               "  joy                etat du joystick\n"
               "  tactile [on|off]   etat de la dalle tactile, suivi des appuis\n"
               "  sd                 carte microSD : taille, fabricant, bloc 0\n"
               "  sd test            ecrit, relit puis remet les 64 derniers blocs\n"
               "  son                etat du son et du codec\n"
               "  son on | off       joue ou arrete la melodie\n"
               "  sdram              teste la memoire SDRAM\n"
               "  ecran [image]      lvgl, rouge, vert, bleu, blanc, noir, bandes ou mire\n"
               "  clear              efface l'ecran du terminal\n");
    } else if (strcmp(cmd, "led") == 0) {
        led_t color = (arg != NULL) ? leds_find(arg) : LED_COUNT;
        if (color == LED_COUNT) {
            printf("Usage : led verte|orange|rouge|bleue\n");
            return;
        }
        model_set_color(color);
        printf("LED %s\n", leds_name(color));
    } else if (strcmp(cmd, "start") == 0) {
        model_set_running(1U);
        printf("Clignotement en marche\n");
    } else if (strcmp(cmd, "stop") == 0) {
        model_set_running(0U);
        printf("Clignotement arrete\n");
    } else if (strcmp(cmd, "status") == 0) {
        model_print();
    } else if (strcmp(cmd, "pot") == 0) {
        printf("Potentiometre : %lu / %u (%lu conversions)\n",
               (unsigned long)pot_value, POT_MAX, (unsigned long)pot_count);
    } else if (strcmp(cmd, "joy") == 0) {
        cmd_joy();
    } else if (strcmp(cmd, "tactile") == 0) {
        cmd_touch(arg);
    } else if (strcmp(cmd, "sd") == 0) {
        cmd_sd(arg);
    } else if (strcmp(cmd, "son") == 0) {
        if (arg == NULL) {
            sound_notify(SOUND_PROBE); /* réponse par NOTIFY_SOUND */
        } else if (strcmp(arg, "on") == 0 || strcmp(arg, "off") == 0) {
            sound_model.volume = pot_to_volume(pot_value);
            sound_model.on = (strcmp(arg, "on") == 0);
            sound_notify(SOUND_CHANGED);
            printf("Son %s\n", sound_model.on ? "demande" : "arrete");
        } else {
            printf("Usage : son [on|off]\n");
        }
    } else if (strcmp(cmd, "sdram") == 0) {
        printf("Test de la SDRAM en cours\n");
        xTaskNotify(display_handle, NOTIFY_SDRAM_TEST, eSetBits); /* réponse par NOTIFY_DISPLAY */
    } else if (strcmp(cmd, "ecran") == 0) {
        picture_t picture = PICTURE_BLACK;
        while (arg != NULL && picture < PICTURE_COUNT && strcmp(arg, picture_names[picture]) != 0) {
            picture++;
        }
        if (picture == PICTURE_COUNT) {
            printf("Usage : ecran [lvgl|rouge|vert|bleu|blanc|noir|bandes|mire]\n");
            return;
        }
        if (arg != NULL) {
            display_model = picture;
        }
        xTaskNotify(display_handle, NOTIFY_LCD_CHANGED, eSetBits); /* réponse par NOTIFY_DISPLAY */
    } else if (strcmp(cmd, "clear") == 0) {
        printf("\033[2J\033[H"); /* séquences VT100 : effacer l'écran, curseur en haut à gauche */
    } else {
        printf("Commande inconnue : %s (taper help)\n", cmd);
    }
}

/* Traite les caractères reçus : écho, effacement arrière, exécution sur CR ou LF
 * (CR suivi de LF compte pour une seule fin de ligne). */
void console_process(void)
{
    static int last;
    int c;

    while ((c = console_getc()) >= 0) {
        if (c == '\n' && last == '\r') {
            last = c;
            continue;
        }
        last = c;

        if (c == '\r' || c == '\n') {
            printf("\n");
            line[line_len] = '\0';
            console_execute(line);
            line_len = 0;
            printf("> ");
        } else if (c == '\b' || c == 0x7F) {
            if (line_len > 0U) {
                line_len--;
                printf("\b \b");
            }
        } else if (c >= 0x20 && c < 0x7F && line_len < (LINE_MAX_LEN - 1U)) {
            line[line_len++] = (char)c;
            printf("%c", c);
        }
    }
}

/* Réaffiche l'invite et la ligne en cours de saisie, après un message. */
void console_reprint_line(void)
{
    printf("> %.*s", (int)line_len, line);
}

/* Affiche un événement du tactile ; point = NULL pour le relâchement. */
void console_report_touch(const char *what, const touch_point_t *point)
{
    printf("\r\033[KTactile : %s", what); /* début de ligne, effacée (VT100) */
    if (point != NULL) {
        uint16_t x;
        uint16_t y;

        touch_to_screen(point, &x, &y);
        printf(" ecran x=%u y=%u (brut x=%u y=%u, %u doigt%s)", x, y, point->x, point->y,
               point->count, (point->count > 1U) ? "s" : "");
    }
    printf("\n> %.*s", (int)line_len, line);
}

/* Appuis du joystick et état obtenu, affichés sans perdre la ligne en cours de saisie. */
void console_report_joy(uint32_t presses, const char *suffix)
{
    printf("\r\033[KJoystick :"); /* début de ligne, effacée (VT100) */
    joy_print(presses);
    printf("%s -> ", suffix);
    model_print();
    printf("> %.*s", (int)line_len, line);
}

/* État du codec et du son, rangé par la tâche son, affiché sans perdre la ligne en cours de saisie. */
void console_report_sound(void)
{
    printf("\r\033[KCodec audio %s (adresse 0x%02X, identifiant 0x%04X, revision 0x%04X)\n",
           sound_codec_ready ? "pret" : "absent", (unsigned)AUDIO_CODEC_ADDRESS,
           audio_codec_id(), audio_codec_revision());
    printf("Son %s, melodie, volume %lu/%u, %lu remplissages, %lu retards, %lu erreurs DMA, servo 0x%04X\n> %.*s",
           sound_playing ? "en marche" : (sound_failed ? "en echec" : "arrete"),
           (unsigned long)sound_model.volume,
           SOUND_VOLUME_MAX, (unsigned long)sound_refill_count,
           (unsigned long)sound_late_count, (unsigned long)audio_out_errors(),
           audio_codec_dc_servo(), (int)line_len, line);
}

/* État de la SDRAM et de l'écran, rangé par la tâche écran, affiché sans perdre la ligne en cours de saisie. */
void console_report_display(void)
{
    printf("\r\033[K");
    if (!sdram_ready) {
        printf("SDRAM absente\n");
    } else if (sdram_test_ms == 0U) {
        printf("SDRAM prete (0x%08lX, %lu Mo)\n", (unsigned long)SDRAM_ADDRESS,
               (unsigned long)(SDRAM_SIZE / (1024UL * 1024UL)));
    } else {
        printf("SDRAM : %lu Mo testes, %lu erreurs, %lu ms\n",
               (unsigned long)(SDRAM_SIZE / (1024UL * 1024UL)),
               (unsigned long)sdram_report.errors, (unsigned long)sdram_test_ms);
        if (sdram_report.errors != 0U) {
            printf("Premiere erreur en 0x%08lX : attendu 0x%08lX, lu 0x%08lX\n",
                   (unsigned long)sdram_report.first_address, (unsigned long)sdram_report.expected,
                   (unsigned long)sdram_report.read);
        }
    }
    static const char *const lcd_messages[] = {
        [LCD_OK]          = "pret",
        [LCD_ERROR_DSI]   = "liaison DSI en echec",
        [LCD_ERROR_ID]    = "puce absente ou inattendue",
        [LCD_ERROR_LTDC]  = "LTDC en echec",
        [LCD_ERROR_PANEL] = "reglage de la puce en echec",
    };
    printf("Ecran %s (identifiant 0x%02lX), image %s\n", lcd_messages[lcd_status],
           (unsigned long)lcd_id(), picture_names[display_model]);
    if (ui_ready) {
        printf("LVGL : %lu morceaux affiches, travail %lu ms au plus, memoire %lu %%\n",
               (unsigned long)ui_stats.flush_count, (unsigned long)ui_stats.process_max_ms,
               (unsigned long)ui_stats.mem_used_percent);
        printf("Tactile vu par LVGL : %lu appuis, %lu erreurs I2C\n",
               (unsigned long)ui_stats.touch_presses, (unsigned long)ui_stats.touch_errors);
    } else {
        printf("LVGL en echec\n");
    }
    printf("> %.*s", (int)line_len, line);
}

/* Durée en µs affichée en ms avec deux décimales, et débit en Ko/s pour les blocs de test */
static void print_duration(const char *what, uint32_t us)
{
    printf("%s en %lu,%02lu ms, %lu Ko/s", what, (unsigned long)(us / 1000U),
           (unsigned long)((us % 1000U) / 10U),
           (unsigned long)((STORAGE_TEST_BYTES / 1024U) * 1000000UL / us));
}

/* Nom du type de partition (table MBR du bloc 0) */
static const char *partition_name(uint8_t type)
{
    switch (type) {
    case 0x00U: return "vide";
    case 0x01U: return "FAT12";
    case 0x04U: case 0x06U: case 0x0EU: return "FAT16";
    case 0x07U: return "exFAT ou NTFS";
    case 0x0BU: case 0x0CU: return "FAT32";
    case 0x83U: return "Linux";
    default: return "autre";
    }
}

/* Compte rendu de la tâche stockage */
void console_report_storage(void)
{
    static const char *const steps[] = {
        [TEST_SAVE]    = "sauvegarde",
        [TEST_WRITE]   = "ecriture",
        [TEST_READ]    = "relecture",
        [TEST_RESTORE] = "remise du contenu d'origine",
        [TEST_VERIFY]  = "verification de la remise",
    };
    const storage_report_t *r = &storage_report;
    const sd_info_t *info = &r->info;

    printf("\r\033[K");
    if (r->present != 1) {
        printf((r->present == 0) ? "Pas de carte SD\n" : "Detection de la carte SD illisible (MFX)\n");
    } else if (!r->opened) {
        printf("La carte SD ne repond pas (erreur HAL 0x%08lX)\n", (unsigned long)r->hal_error);
    } else if (r->request == NOTIFY_SD_INFO) {
        printf("Carte %s : %lu Mo (%lu blocs de %u octets)\n",
               info->high_capacity ? "SDHC/SDXC" : "SDSC",
               (unsigned long)(info->block_count / (1024U * 1024U / SD_BLOCK_SIZE)),
               (unsigned long)info->block_count, SD_BLOCK_SIZE);
        printf("Fabricant 0x%02lX, OEM %s, produit %s version %lu.%lu, serie 0x%08lX, fabriquee %02lu/%lu\n",
               (unsigned long)info->manufacturer, info->oem, info->product,
               (unsigned long)(info->revision >> 4), (unsigned long)(info->revision & 0x0FU),
               (unsigned long)info->serial, (unsigned long)info->month, (unsigned long)info->year);
        printf("Bus 4 bits a %lu kHz, initialisation en %lu ms\n",
               (unsigned long)info->clock_khz, (unsigned long)info->init_ms);
        if (!r->block0_read) {
            printf("Lecture du bloc 0 impossible (erreur HAL 0x%08lX)\n", (unsigned long)r->hal_error);
        } else if (!r->signature_ok) {
            printf("Bloc 0 lu en %lu us : pas de signature 55 AA, carte non formatee\n",
                   (unsigned long)r->block0_us);
        } else {
            printf("Bloc 0 lu en %lu us : signature 55 AA, 1re partition 0x%02X (%s) a partir du bloc %lu\n",
                   (unsigned long)r->block0_us, r->partition_type,
                   partition_name(r->partition_type), (unsigned long)r->partition_first);
        }
    } else {
        printf("Test %lu : blocs %lu a %lu (%u Ko)\n", (unsigned long)r->number,
               (unsigned long)r->first_block,
               (unsigned long)(r->first_block + STORAGE_TEST_BLOCKS - 1U),
               STORAGE_TEST_BYTES / 1024U);
        if (r->write_us != 0U) {
            print_duration("Ecriture", r->write_us);
            printf("\n");
        }
        if (r->read_us != 0U) {
            print_duration("Relecture", r->read_us);
            printf(" : %lu octets differents\n", (unsigned long)r->diff_bytes);
        }
        if (r->restore_us != 0U && r->failed != TEST_VERIFY) {
            print_duration("Contenu d'origine remis", r->restore_us);
            printf(" : %lu octets differents\n", (unsigned long)r->restore_diff);
        }
        if (r->failed != TEST_DONE) {
            printf("Test SD en echec a l'etape %s (erreur HAL 0x%08lX)\n", steps[r->failed],
                   (unsigned long)r->hal_error);
        } else {
            printf("Test SD %s\n", (r->diff_bytes == 0U && r->restore_diff == 0U) ? "OK" : "EN ECHEC");
        }
    }
    printf("> %.*s", (int)line_len, line);
}
