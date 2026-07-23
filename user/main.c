#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/select.h> 

#define LCD_W       240         /* chiều rộng màn hình (pixel) */
#define LCD_H       320         /* chiều cao màn hình (pixel)  */
#define CELL        8           /* mỗi ô rắn = 8x8 pixel       */
#define GRID_W      (LCD_W / CELL)              /* 30 ô ngang   */
#define GRID_H      ((LCD_H - 20) / CELL)       /* 37 ô dọc     */
#define MAX_LEN     (GRID_W * GRID_H)           /* 1110 ô max   */
#define STATUS_Y    (LCD_H - 20)                /* y vùng score */

/* ================================================================== */
/*  MÀU SẮC (RGB565 hex string)                                       */
/* ================================================================== */
#define BLACK   "0000"
#define WHITE   "FFFF"
#define YELLOW  "FFE0"

/* ================================================================== */
/*  ĐƯỜNG DẪN DEVICE                                                  */
/* ================================================================== */
#define LCD_DEV "/dev/snake_ili9341"
#define BTN_DEV "/dev/my_button_device"

/* ================================================================== */
/*  HƯỚNG DI CHUYỂN                                                   */
/* ================================================================== */
#define UP      0
#define DOWN    1
#define LEFT    2
#define RIGHT   3

/* ================================================================== */
/*  KIỂU DỮ LIỆU                                                      */
/* ================================================================== */
typedef struct {
    int x; /* cột (0 → 29) */
    int y; /* hàng (0 → 36) */
} Point;

/* ================================================================== */
/*  BIẾN TOÀN CỤC                                                     */
/* ================================================================== */
static int   lcd_fd;                /* file descriptor màn hình */
static int   btn_fd;                /* file descriptor nút bấm  */

static Point snake[MAX_LEN];        /* mảng tọa độ từng đốt rắn */
static int   snake_len;             /* số đốt hiện tại           */
static int   direction;             /* hướng đang đi             */

static Point food;                  /* tọa độ thức ăn            */
static int   score;                 /* điểm số                   */
static int   speed;                 /* tốc độ (1→10)             */



/* Gửi string lệnh xuống /dev/snake_ili9341 */
static void lcd_send(const char *cmd)
{
    write(lcd_fd, cmd, strlen(cmd));
}

/* Vẽ 1 pixel tại (x,y) với màu color */
static void lcd_pixel(int x, int y, const char *color)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "pixel %d %d %s", x, y, color);
    lcd_send(buf);
}

/* Vẽ chuỗi text tại (x,y) */
static void lcd_text(int x, int y, const char *text)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "text %d %d %s", x, y, text);
    lcd_send(buf);
}

// vẽ ô vuông 8x8 pixel
static void draw_cell(int gx, int gy, const char *color)
{
    int px = gx * CELL; /* pixel x bắt đầu */
    int py = gy * CELL; /* pixel y bắt đầu */
    int i, j;

    for (i = 0; i < CELL; i++)         /* 8 hàng */
        for (j = 0; j < CELL; j++)     /* 8 cột  */
            lcd_pixel(px + j, py + i, color);
}

static void draw_status(void)
{
    char buf[32];
    int text_x, text_w;
    int x, y;

    /* Xóa vùng status (20px cuối màn) */
    for (y = STATUS_Y; y < LCD_H; y++)
        for (x = 0; x < LCD_W; x++)
            lcd_pixel(x, y, BLACK);

    /* Tạo chuỗi "score:10  speed:2" */
    snprintf(buf, sizeof(buf), "score:%d  speed:%d", score, speed);

    /* Căn giữa: mỗi ký tự rộng 9px (8px font + 1px space) */
    text_w = strlen(buf) * 9;
    text_x = (LCD_W - text_w) / 2;

    /* Vẽ text màu vàng */
    lcd_text(text_x, STATUS_Y + 4, buf);
}


static void spawn_food(void)
{
    int i, ok;

    /* Tìm ô trống không trùng với thân rắn */
    do {
        food.x = rand() % GRID_W;
        food.y = rand() % GRID_H;
        ok = 1;
        for (i = 0; i < snake_len; i++) {
            if (snake[i].x == food.x && snake[i].y == food.y) {
                ok = 0; 
                break;
            }
        }
    } while (!ok);

    
    draw_cell(food.x, food.y, YELLOW);
}


static void game_init(void)
{
    int i;

    lcd_send("clear");

    snake_len = 3;
    direction = RIGHT;
    score     = 0;
    speed     = 1;

    /* Rắn bắt đầu ở giữa màn, nằm ngang
     * head tại (15,18), body (14,18), tail (13,18) */
    for (i = 0; i < snake_len; i++) {
        snake[i].x = GRID_W / 2 - i;
        snake[i].y = GRID_H / 2;
        draw_cell(snake[i].x, snake[i].y, WHITE);
    }

    /* Sinh thức ăn đầu tiên */
    srand(time(NULL));
    spawn_food();

    /* Vẽ score và speed */
    draw_status();
}

static int move_snake(void)
{
    int i;
    Point new_head;

    /* Tính tọa độ head mới dựa theo hướng */
    new_head = snake[0];
    switch (direction) {
    case UP:    
    new_head.y--;
        break;
    case DOWN: 
    new_head.y++;
        break;
    case LEFT:  
    new_head.x--;
        break;
    case RIGHT: 
    new_head.x++;
        break;
    }

    /* Kiểm tra đâm tường */
    if (new_head.x < 0 || new_head.x >= GRID_W ||
        new_head.y < 0 || new_head.y >= GRID_H)
        return 0; /* game over */

    /* Kiểm tra đâm thân */
    for (i = 0; i < snake_len; i++) {
        if (snake[i].x == new_head.x && snake[i].y == new_head.y)
            return 0; /* game over */
    }

    /* Ăn mồi */
    if (new_head.x == food.x && new_head.y == food.y) {
        score += 10;
        if (speed < 10)
        {
         speed++;
        }
        /* Dịch toàn thân về sau 1 vị trí */
        for (i = snake_len; i > 0; i--)
            snake[i] = snake[i - 1];

        /* Đặt head mới vào đầu mảng */
        snake[0] = new_head;
        snake_len++; /* rắn dài thêm 1 */

        /* Vẽ head mới */
        draw_cell(new_head.x, new_head.y, WHITE);

        /* Sinh thức ăn mới và cập nhật score */
        spawn_food();
        draw_status();

    } else {
        /* Xóa đuôi cũ */
        draw_cell(snake[snake_len - 1].x, snake[snake_len - 1].y, BLACK);

        /* Dịch toàn thân về sau 1 vị trí */
        for (i = snake_len - 1; i > 0; i--)
            snake[i] = snake[i - 1];

        /* Đặt head mới */
        snake[0] = new_head;

        /* Vẽ head mới */
        draw_cell(new_head.x, new_head.y, WHITE);
    }

    return 1; /* còn sống */
}


static void update_direction(char key)
{
    switch (key) {
    case 'U':
        if (direction != DOWN){
         direction = UP;
        }   
         break;
    case 'D':
        if (direction != UP){
            direction = DOWN;
          }  break;
    case 'L':
        if (direction != RIGHT){
         direction = LEFT;
        }
          break;
    case 'R':
        if (direction != LEFT){
         direction = RIGHT;
        }
         break;
    default: break;
    }

}


static void game_over(void)
{
    char key;
    int flags;

    lcd_send("gameover");

    /* Chuyển sang blocking để chờ ENTER */
    flags = fcntl(btn_fd, F_GETFL, 0);
    fcntl(btn_fd, F_SETFL, flags & ~O_NONBLOCK);

    while (1) {
        read(btn_fd, &key, 1);
        if (key == 'E'){
        break;
        }
    }

    /* Khôi phục non-blocking */
    fcntl(btn_fd, F_SETFL, flags);
}
int main(void)
{
    struct timespec ts;
    char key;

    lcd_fd = open(LCD_DEV, O_WRONLY);
    if (lcd_fd < 0) { perror("Khong mo duoc man hinh"); return -1; }

    btn_fd = open(BTN_DEV, O_RDONLY | O_NONBLOCK); /* thêm O_NONBLOCK khi open */
    if (btn_fd < 0) {
        perror("Khong mo duoc nut bam");
        close(lcd_fd);
        return -1;
    }

    while (1) {
        game_init();

        while (1) {
            key = 0;
            read(btn_fd, &key, 1); /* non-blocking vì đã open O_NONBLOCK */
            if (key){
             update_direction(key);
            }
            if (!move_snake()){// check xem  = 0 thoát while 
            break;
            }
            /* Delay 500ms */
            ts.tv_sec  = 0;
            ts.tv_nsec = 500 * 1000000L;
            nanosleep(&ts, NULL);
        }

        game_over();
    }

    close(lcd_fd);
    close(btn_fd);
    return 0;
}