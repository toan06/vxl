#include <xc.h>
#include <stdint.h>
// ---- Config bits ----
#pragma config FOSC = HS        // thach anh HS
#pragma config WDTE = OFF
#pragma config PWRTE = ON
#pragma config BOREN = ON
#pragma config LVP = OFF        // RB3 la I/O, khong dung lap trinh dien ap thap
#pragma config CPD = OFF
#pragma config WRT = OFF
#pragma config CP = OFF
// !!! DOI CHO DUNG VOI THACH ANH TREN MACH (4000000 / 8000000 / 20000000) !!!
#define _XTAL_FREQ 20000000UL
// ---- Dia chi I2C cua module LCD: thu 0x27, neu khong len thi doi 0x3F ----
#define LCD_ADDR   (0x27 << 1)
// ---- Dinh nghia chan ----
#define DHT_PIN    RA5
#define DHT_TRIS   TRISA5
#define BTN_SET    RB0
#define BTN_NEXT   RB1
#define BTN_UP     RB5
#define BTN_DOWN   RB4
#define BUZZER     RA0
#define FAN        RC2
#define LED_RED    RD3     // neu LED do la D2 thi doi thanh RD2
#define LED_OK     RD2     // ... va doi cai nay thanh RD3
// ---- Gioi han nguong ----
#define T_MIN 0
#define T_MAX 50      // DHT11 do 0..50 do C
#define H_MIN 20
#define H_MAX 90      // DHT11 do 20..90 %
// ---- EEPROM ----
#define EE_ADDR_T  0
#define EE_ADDR_H  1
// =====================================================================
//  EEPROM noi
// =====================================================================
static uint8_t ee_read(uint8_t addr)
{
    EEADR = addr;
    EEPGD = 0;
    RD = 1;
    return EEDATA;
}
static void ee_write(uint8_t addr, uint8_t data)
{
    while (WR);
    EEADR = addr;
    EEDATA = data;
    EEPGD = 0;
    WREN = 1;
    GIE = 0;
    EECON2 = 0x55;
    EECON2 = 0xAA;
    WR = 1;
    GIE = 1;
    WREN = 0;
    while (WR);
}
// =====================================================================
//  I2C phan cung (MSSP) - master
// =====================================================================
static void i2c_init(void)
{
    TRISC3 = 1;
    TRISC4 = 1;
    SSPCON = 0x28;                              // I2C master, bat MSSP
    SSPCON2 = 0;
    SSPADD = (_XTAL_FREQ / (4UL * 100000UL)) - 1; // 100 kHz
    SSPSTAT = 0x80;
}
static void i2c_wait(void)
{
    while ((SSPCON2 & 0x1F) || (SSPSTAT & 0x04));
}

static void i2c_write_byte(uint8_t addr, uint8_t data)
{
    i2c_wait(); SEN = 1;
    i2c_wait(); SSPBUF = addr;
    i2c_wait(); SSPBUF = data;
    i2c_wait(); PEN = 1;
    i2c_wait();
}
// =====================================================================
//  LCD1602 qua PCF8574 (P0=RS P1=RW P2=EN P3=BL P4..P7=D4..D7)
// =====================================================================
#define LCD_RS 0x01
#define LCD_EN 0x04
#define LCD_BL 0x0
static void lcd_nibble(uint8_t nib, uint8_t rs)
{
    uint8_t d = (uint8_t)((nib & 0xF0) | LCD_BL | (rs ? LCD_RS : 0));
    i2c_write_byte(LCD_ADDR, d);
    i2c_write_byte(LCD_ADDR, d | LCD_EN);
    __delay_us(2);
    i2c_write_byte(LCD_ADDR, d);
    __delay_us(50);
}
static void lcd_send(uint8_t val, uint8_t rs)
{
    lcd_nibble(val & 0xF0, rs);
    lcd_nibble((uint8_t)(val << 4), rs);
}
static void lcd_cmd(uint8_t c)
{
    lcd_send(c, 0);
    if (c < 4) __delay_ms(2);
}
static void lcd_init(void)
{
    __delay_ms(100);
    lcd_nibble(0x30, 0); __delay_ms(5);
    lcd_nibble(0x30, 0); __delay_ms(1);
    lcd_nibble(0x30, 0); __delay_ms(1);
    lcd_nibble(0x20, 0); __delay_ms(1);   // 4-bit
    lcd_cmd(0x28);                        // 2 dong, 5x8
    lcd_cmd(0x0C);                        // bat hien thi, tat con tro
    lcd_cmd(0x06);                        // tu dong tang con tro
    lcd_cmd(0x01);                        // xoa man hinh
}

static void lcd_goto(uint8_t row, uint8_t col)
{
    lcd_cmd((row ? 0xC0 : 0x80) + col);
}
static void lcd_putc(char c) { lcd_send((uint8_t)c, 1); }
static void lcd_puts(const char *s) { while (*s) lcd_putc(*s++); }
// in so 2 chu so (co chu so 0 o dau)
static void lcd_put2(uint8_t v)
{
    lcd_putc((char)('0' + (v / 10) % 10));
    lcd_putc((char)('0' + v % 10));
}
// =====================================================================
//  DHT11
// =====================================================================
// tra ve 1 neu OK, 0 neu loi
static uint8_t dht11_read(uint8_t *hum, uint8_t *temp)
{
    uint8_t data[5] = {0, 0, 0, 0, 0};
    uint8_t i, j, t;

    // Start: keo thap >= 18 ms
    DHT_TRIS = 0;
    DHT_PIN = 0;
    __delay_ms(20);
    DHT_PIN = 1;
    __delay_us(30);
    DHT_TRIS = 1;                       // tha ra, tro keo len
    // Cho DHT keo thap 80us, keo cao 80us
    t = 0; while (DHT_PIN)  { __delay_us(1); if (++t > 100) return 0; }
    t = 0; while (!DHT_PIN) { __delay_us(1); if (++t > 120) return 0; }
    t = 0; while (DHT_PIN)  { __delay_us(1); if (++t > 120) return 0; }
    for (i = 0; i < 5; i++) {
        for (j = 0; j < 8; j++) {
            t = 0; while (!DHT_PIN) { __delay_us(1); if (++t > 100) return 0; }
            __delay_us(40);             // sau 40us: muc cao => bit 1
            data[i] <<= 1;
            if (DHT_PIN) data[i] |= 1;
            t = 0; while (DHT_PIN)  { __delay_us(1); if (++t > 120) return 0; }
        }
    }
    if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4]) return 0;
    *hum  = data[0];
    *temp = data[2];
    return 1;
}
// =====================================================================
//  Nut nhan (muc 0 = nhan), co chong doi
// =====================================================================
// Doc nut: tra ve 1 khi vua duoc nhan (bat canh xuong), co lap lai khi giu
static uint8_t btn_event(uint8_t level, uint8_t *prev, uint8_t *hold)
{
    uint8_t ev = 0;
    if (level == 0) {                       // dang nhan
        if (*prev) {                        // vua nhan
            ev = 1;
            *hold = 0;
        } else if (*hold < 255) {
            (*hold)++;
            if (*hold > 40 && (*hold % 5) == 0) ev = 1;   // giu lau => lap lai
        }
    }
    *prev = (level != 0);
    return ev;
}

// =====================================================================
//  Chuong trinh chinh
// =====================================================================
static uint8_t thrT, thrH;          // nguong nhiet do, do am
static uint8_t curT, curH;          // gia tri hien tai
static uint8_t sensorOK = 0;
static uint8_t editMode = 0;        // 0: xem, 1: chinh nguong
static uint8_t editSel = 0;         // 0: nguong T, 1: nguong H
// =====================================================================
//  UART (HC-05): nhan bang ngat, gui bang cach cho TXIF
// =====================================================================
volatile uint8_t rxBuf[32];
volatile uint8_t rxHead = 0, rxTail = 0;
void __interrupt() isr(void)
{
    if (RCIF) {
        if (OERR)      { CREN = 0; CREN = 1; }      // tran bo dem: reset bo nhan
        else if (FERR) { (void)RCREG; }             // loi khung: bo ky tu
        else           { rxBuf[rxHead] = RCREG; rxHead = (rxHead + 1) & 31; }
    }
}
static void uart_init(void)
{
    TRISC6 = 0;
    TRISC7 = 1;
    TXSTA = 0x24;                                   // TXEN, BRGH = 1
    RCSTA = 0x90;                                   // SPEN, CREN
    SPBRG = (_XTAL_FREQ / (16UL * 9600UL)) - 1;     // 9600 baud
    RCIE = 1;
    PEIE = 1;
    GIE = 1;
}
static void uart_putc(char c) { while (!TXIF); TXREG = c; }
static void uart_puts(const char *s) { while (*s) uart_putc(*s++); }
static void uart_num(uint8_t v)
{
    if (v >= 100) uart_putc((char)('0' + v / 100));
    if (v >= 10)  uart_putc((char)('0' + (v / 10) % 10));
    uart_putc((char)('0' + v % 10));
}
static void send_status(uint8_t alarm)
{
    uart_puts("T=");   uart_num(curT);
    uart_puts(",H=");  uart_num(curH);
    uart_puts(",TT="); uart_num(thrT);
    uart_puts(",TH="); uart_num(thrH);
    uart_puts(",A=");  uart_putc((char)('0' + alarm));
    uart_puts(",OK="); uart_putc((char)('0' + sensorOK));
    uart_putc('\n');
}
// Xu ly lenh nhan duoc. Tra ve 1 neu nguong vua thay doi.
static uint8_t uart_process(void)
{
    static char line[12];
    static uint8_t n = 0;
    uint8_t changed = 0, i, val, ok;
    while (rxTail != rxHead) {
        char c = rxBuf[rxTail];
        rxTail = (rxTail + 1) & 31;
        if (c == '\n' || c == '\r') {
            if (n >= 4 && line[0] == 'S' && line[2] == '=') {
                val = 0; ok = 1;
                for (i = 3; i < n; i++) {
                    if (line[i] < '0' || line[i] > '9') { ok = 0; break; }
                    val = (uint8_t)(val * 10 + (line[i] - '0'));
                }
                if (ok && line[1] == 'T' && val <= T_MAX) {
                    thrT = val; ee_write(EE_ADDR_T, thrT); changed = 1;
                } else if (ok && line[1] == 'H' && val >= H_MIN && val <= H_MAX) {
                    thrH = val; ee_write(EE_ADDR_H, thrH); changed = 1;
                }
            }
            n = 0;
        } else if (n < 10) {
            line[n++] = c;
        }
    }
    return changed;
}
static void show_screen(uint8_t alarm)
{
    lcd_goto(0, 0);
    if (!editMode) {
        if (sensorOK) {
            lcd_puts("T:"); lcd_put2(curT); lcd_putc(0xDF); lcd_putc('C');
            lcd_puts("  H:"); lcd_put2(curH); lcd_putc('%');
            lcd_puts("  ");
        } else {
            lcd_puts("Loi DHT11!      ");
        }
        lcd_goto(1, 0);
        lcd_puts("Max:"); lcd_put2(thrT); lcd_putc(0xDF); lcd_putc('C');
        lcd_puts(" "); lcd_put2(thrH); lcd_putc('%');
        lcd_puts(alarm ? " !!!" : "    ");
    } else {
        lcd_puts("CHINH NGUONG    ");
        lcd_goto(1, 0);
        lcd_putc(editSel == 0 ? '>' : ' ');
        lcd_puts("T:"); lcd_put2(thrT); lcd_putc(0xDF); lcd_putc('C');
        lcd_putc(editSel == 1 ? '>' : ' ');
        lcd_puts("H:"); lcd_put2(thrH); lcd_putc('%');
        lcd_puts("  ");
    }
}
void main(void)
{
    uint8_t pSet = 1, pNext = 1, pUp = 1, pDown = 1;
    uint8_t hSet = 0, hNext = 0, hUp = 0, hDown = 0;
    uint8_t tick = 100;             // doc DHT ngay lan dau
    uint8_t alarm = 0;
    uint8_t fanDuty = 0;
    uint8_t failCnt = 0;            // so lan doc loi lien tiep
    uint8_t sendFlag = 0;           // 1 = can gui trang thai qua Bluetooth
    uint8_t refresh = 1;
    uint8_t h, t;
    ADCON1 = 0x06;                  // tat analog, tat ca chan la digital
    OPTION_REGbits.nRBPU = 1;       // khong dung pull-up noi (da co tro ngoai)

    TRISB0 = 1; TRISB1 = 1; TRISB4 = 1; TRISB5 = 1;
    TRISA0 = 0; TRISC2 = 0; TRISD2 = 0; TRISD3 = 0;
    BUZZER = 0; FAN = 0; LED_RED = 0; LED_OK = 0;
    // PWM cho quat tren RC2 (CCP1) - khoi dong mem de tranh sut nguon
    T2CON   = 0x04;     // Timer2 bat, prescaler 1:1
    PR2     = 255;
    CCPR1L  = 0;
    CCP1CON = 0x0C;     // CCP1 che do PWM
    // Doc nguong tu EEPROM (lan dau chua co du lieu => dung mac dinh)
    thrT = ee_read(EE_ADDR_T);
    thrH = ee_read(EE_ADDR_H);
    if (thrT > T_MAX) thrT = 30;
    if (thrH < H_MIN || thrH > H_MAX) thrH = 70;
    i2c_init();
    lcd_init();
    uart_init();
    lcd_goto(0, 0); lcd_puts("DHT11 Monitor");
    __delay_ms(1000);
    lcd_cmd(0x01);
    while (1) {
        // ---- Xu ly nut ----
        if (btn_event(BTN_SET, &pSet, &hSet)) {
            if (editMode) {                     // thoat + luu
                ee_write(EE_ADDR_T, thrT);
                ee_write(EE_ADDR_H, thrH);
                editMode = 0;
            } else {
                editMode = 1;
                editSel = 0;
            }
            refresh = 1;
        }
        if (btn_event(BTN_NEXT, &pNext, &hNext)) {
            if (editMode) { editSel ^= 1; refresh = 1; }
        }
        if (btn_event(BTN_UP, &pUp, &hUp)) {
            if (editMode) {
                if (editSel == 0) { if (thrT < T_MAX) thrT++; }
                else              { if (thrH < H_MAX) thrH++; }
                refresh = 1;
            }
        }
        if (btn_event(BTN_DOWN, &pDown, &hDown)) {
            if (editMode) {
                if (editSel == 0) { if (thrT > T_MIN) thrT--; }
                else              { if (thrH > H_MIN) thrH--; }
                refresh = 1;
            }
        }

        // ---- Lenh tu Bluetooth ----
        if (uart_process()) refresh = 1;
        // ---- Doc DHT11 moi ~1.2 s ----
        if (++tick >= 120) {
            tick = 0;
            if (dht11_read(&h, &t)) {
                curH = h; curT = t; sensorOK = 1; failCnt = 0;
            } else {
                // giu gia tri cu, chi bao loi sau 5 lan that bai lien tiep
                if (++failCnt >= 5) { failCnt = 5; sensorOK = 0; }
            }
            refresh = 1;
            sendFlag = 1;
        }
        // ---- Kiem tra nguong ----
        alarm = (sensorOK && (curT > thrT || curH > thrH)) ? 1 : 0;

        LED_RED = alarm;
        BUZZER  = alarm;
        if (alarm) {                    // quat tang toc dan (~0.3 s)
            fanDuty = (fanDuty >= 247) ? 255 : (uint8_t)(fanDuty + 8);
        } else {
            fanDuty = 0;
        }
        CCPR1L = fanDuty;
        LED_OK  = (!alarm && sensorOK) ? 1 : 0;
        if (sendFlag) { send_status(alarm); sendFlag = 0; }
        if (refresh) {
            show_screen(alarm);
            refresh = 0;
        }
        __delay_ms(10);
    }
}
 
