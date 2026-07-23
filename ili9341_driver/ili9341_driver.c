#include <linux/module.h>
#include <linux/spi/spi.h>
#include <linux/gpio/consumer.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/uaccess.h>
#include <linux/of.h>
#include <linux/string.h>
#include "font8x12.h"
#include <linux/types.h>

#define DRIVER_NAME     "snake_game_driver"
#define DEVICE_NAME     "snake_ili9341"
#define CLASS_NAME      "snake_class"

#define ILI9341_SWRESET     0x01
#define ILI9341_SLPOUT      0x11
#define ILI9341_DISPON      0x29
#define ILI9341_CASET       0x2A
#define ILI9341_PASET       0x2B
#define ILI9341_RAMWR       0x2C
#define ILI9341_MADCTL      0x36
#define ILI9341_COLMOD      0x3A
#define ILI9341_FRMCTR1     0xB1
#define ILI9341_DFUNCTR     0xB6
#define ILI9341_PWCTR1      0xC0
#define ILI9341_PWCTR2      0xC1
#define ILI9341_VMCTR1      0xC5
#define ILI9341_VMCTR2      0xC7

#define LCD_WIDTH           240
#define LCD_HEIGHT          320

/* RGB565 colors */
#define COLOR_BLACK         0x0000
#define COLOR_WHITE         0xFFFF
#define COLOR_YELLOW        0xFFE0

#define CMD_BUF_SIZE        64


static struct spi_device *gpio_spi; /* lưu SPI device từ probe */
static struct gpio_desc  *gpio_DC;  /* lưu GPIO DC */
static struct gpio_desc  *gpio_rst; /* lưu GPIO RESET */

typedef struct {
    dev_t           dev_num;
    struct class   *m_class;
    struct cdev     m_cdev;
} m_dev_t;

static m_dev_t mdev;
static char kernel_buf[CMD_BUF_SIZE]; /*buffer nhận lệnh từ user space*/


static void ili9341_write_cmd(uint8_t cmd)
{
    gpiod_set_value(gpio_DC, 0);
    spi_write(gpio_spi, &cmd, 1);
}

static void ili9341_write_data(uint8_t data)
{
    gpiod_set_value(gpio_DC, 1);
    spi_write(gpio_spi, &data, 1);
}

static void ili9341_reset(void)
{
    gpiod_set_value(gpio_rst, 1);
    msleep(10);
    gpiod_set_value(gpio_rst, 0);
    msleep(20);
    gpiod_set_value(gpio_rst, 1);
    msleep(150);
}

static void ili9341_init(void)
{
    ili9341_reset();

    ili9341_write_cmd(ILI9341_SWRESET);
    msleep(120);
    ili9341_write_cmd(ILI9341_PWCTR1);
    ili9341_write_data(0x23);
    ili9341_write_cmd(ILI9341_PWCTR2);
    ili9341_write_data(0x10);
    ili9341_write_cmd(ILI9341_VMCTR1);
    ili9341_write_data(0x3E);
    ili9341_write_data(0x28);
    ili9341_write_cmd(ILI9341_VMCTR2);
    ili9341_write_data(0x86);
    ili9341_write_cmd(ILI9341_MADCTL);
    ili9341_write_data(0xC8);
    ili9341_write_cmd(ILI9341_COLMOD);
    ili9341_write_data(0x55);
    ili9341_write_cmd(ILI9341_FRMCTR1);
    ili9341_write_data(0x00);
    ili9341_write_data(0x18);
    ili9341_write_cmd(ILI9341_DFUNCTR);
    ili9341_write_data(0x08);
    ili9341_write_data(0x82);
    ili9341_write_data(0x27);
    ili9341_write_cmd(ILI9341_SLPOUT);
    msleep(120);
    ili9341_write_cmd(ILI9341_DISPON);
    msleep(20);
}

static void ili9341_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    ili9341_write_cmd(ILI9341_CASET); // trục x
    ili9341_write_data(x0 >> 8); // msb
    ili9341_write_data(x0 & 0xFF); // lsb
    ili9341_write_data(x1 >> 8); 
     ili9341_write_data(x1 & 0xFF);

    ili9341_write_cmd(ILI9341_PASET);// trục y
    ili9341_write_data(y0 >> 8);
     ili9341_write_data(y0 & 0xFF);
    ili9341_write_data(y1 >> 8); 
    ili9341_write_data(y1 & 0xFF);

    ili9341_write_cmd(ILI9341_RAMWR); // bắt đầu nhận pixel 
}

static void ili9341_draw_pixel(uint16_t x, uint16_t y, uint16_t color)
{   
    // kiểm tra nếu ra ngoài màn hình thì k vẽ
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT)
    {
    return;
    }
    ili9341_set_window(x, y, x, y);
    gpiod_set_value(gpio_DC, 1); // gửi data
    uint8_t buf[2] = { color >> 8, color & 0xFF }; // màu RGB565 tách thành 2 byte
    spi_write(gpio_spi, buf, 2);
}

static void ili9341_fill_screen(uint16_t color)
{
    uint32_t i;
    uint8_t buf[2] = { color >> 8, color & 0xFF };

    ili9341_set_window(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1); // mở toàn bộ màn hình 
    gpiod_set_value(gpio_DC, 1);
    for (i = 0; i < (uint32_t)LCD_WIDTH * LCD_HEIGHT; i++) // ghi toàn bộ data lên màn hình 
        spi_write(gpio_spi, buf, 2);
}

static void ili9341_draw_char(uint16_t x, uint16_t y, char c, uint16_t color)
{
    int row, col;
    uint8_t line;

    if (c < FONT_START || c > 0x7E) return;

    for (row = 0; row < FONT_HEIGHT; row++) {
        line = font8x12[c - FONT_START][row]; /* hàng bình thường */
        for (col = 0; col < FONT_WIDTH; col++) {
            /* Chỉ mirror ngang */
            if (line & (0x01 << col)) {
                ili9341_draw_pixel(x + (FONT_WIDTH - 1 - col), y + row, color);
            }
        }
    }
}
static void ili9341_draw_string(uint16_t x, uint16_t y, const char *str, uint16_t color)
{
    int len = strlen(str);
    int i;

    for (i = 0; i < len; i++) {
        /* Vẽ từ phải sang trái */
        ili9341_draw_char(x + (len - 1 - i) * (FONT_WIDTH + 1), y, str[i], color);
    }
}

static void ili9341_draw_gameover(void)
{
    ili9341_fill_screen(COLOR_BLACK);
    ili9341_draw_string(70, 140, "Game Over!", COLOR_WHITE);
    ili9341_draw_string(60, 160, "Play Again?", COLOR_YELLOW);
    ili9341_draw_string(20, 180, "Press ENTER button", COLOR_YELLOW);
}


static void user_send_command(char *cmd, size_t len)
{
    int x, y;
    unsigned int color;
    char text[48];

    /* clear - xóa màn hình */
    if (strncmp(cmd, "clear", 5) == 0) {
        ili9341_fill_screen(COLOR_BLACK);
    }
    /* fill color - fill toàn màn 1 màu */
    else if (sscanf(cmd, "fill %x", &color) == 1) {
        ili9341_fill_screen((uint16_t)color);
    }
    /* pixel x y color - vẽ 1 pixel */
    else if (sscanf(cmd, "pixel %d %d %x", &x, &y, &color) == 3) {
        ili9341_draw_pixel((uint16_t)x, (uint16_t)y, (uint16_t)color);
    }
    /* text x y string - vẽ text */
    else if (sscanf(cmd, "text %d %d %47[^\n]", &x, &y, text) == 3) {
        ili9341_draw_string((uint16_t)x, (uint16_t)y, text, COLOR_YELLOW);
    }
    /* gameover - hiện màn hình thua */
    else if (strncmp(cmd, "gameover", 8) == 0) {
        ili9341_draw_gameover();
    }
}



static int snake_open(struct inode *inode, struct file *file)
{
    pr_info("%s: open\n", DRIVER_NAME);
    return 0;
}

static int snake_release(struct inode *inode, struct file *file)
{
    pr_info("%s: close\n", DRIVER_NAME);
    return 0;
}

static ssize_t snake_write(struct file *filp, const char __user *user_buf,
                           size_t size, loff_t *offset)
{
    size_t len = min(size, (size_t)(CMD_BUF_SIZE - 1));

    if (copy_from_user(kernel_buf, user_buf, len))
        return -1;

    kernel_buf[len] = '\0'; // kết thúc chuỗi
    user_send_command(kernel_buf, len);
    memset(kernel_buf, 0, CMD_BUF_SIZE); // xóa buff sau khi dùng xong

    return size; // báo user đã đủ số byte
}

static struct file_operations snake_fops = {
    .owner   = THIS_MODULE,
    .open    = snake_open,
    .release = snake_release,
    .write   = snake_write,
};


static int snake_probe(struct spi_device *spi)
{
    int ret;

    pr_info("%s: probe called\n", DRIVER_NAME);

    gpio_spi = spi;
    spi->mode = SPI_MODE_0;
    spi->bits_per_word = 8;
    ret = spi_setup(spi);
    if (ret) {
        dev_err(&spi->dev, "spi_setup failed\n");
        return ret;
    }

    gpio_DC = devm_gpiod_get(&spi->dev, "dc", GPIOD_OUT_LOW);
    if (IS_ERR(gpio_DC)) {
        dev_err(&spi->dev, "Failed to get DC gpio\n");
        return PTR_ERR(gpio_DC);
    }

    gpio_rst = devm_gpiod_get(&spi->dev, "reset", GPIOD_OUT_HIGH);
    if (IS_ERR(gpio_rst)) {
        dev_err(&spi->dev, "Failed to get RST gpio\n");
        return PTR_ERR(gpio_rst);
    }

    ili9341_init();
    ili9341_fill_screen(COLOR_BLACK);

    pr_info("%s: display ready\n", DRIVER_NAME);
    return 0;
}

static int snake_remove(struct spi_device *spi)
{
    ili9341_fill_screen(COLOR_BLACK);
    pr_info("%s: removed\n", DRIVER_NAME);
    return 0;
}



static const struct of_device_id snake_of_match[] = {
    { .compatible = "snake_game_ili9341" },
    { }
};
MODULE_DEVICE_TABLE(of, snake_of_match);

static struct spi_driver snake_spi_driver = {
    .driver = {
        .name           = DRIVER_NAME,
        .of_match_table = snake_of_match,
    },
    .probe  = snake_probe,
    .remove = snake_remove,
};


static int __init snake_init(void)
{
    if (alloc_chrdev_region(&mdev.dev_num, 0, 1, "snake_cdev") < 0) {
        pr_err("%s: Failed to allocate chrdev region\n", DRIVER_NAME);
        return -1;
    }

    mdev.m_class = class_create(THIS_MODULE, CLASS_NAME);
    if (mdev.m_class == NULL) {
        pr_err("%s: Failed to create class\n", DRIVER_NAME);
        unregister_chrdev_region(mdev.dev_num, 1);
        return -1;
    }

    if (device_create(mdev.m_class, NULL, mdev.dev_num,
                      NULL, DEVICE_NAME) == NULL) {
        pr_err("%s: Failed to create device\n", DRIVER_NAME);
        class_destroy(mdev.m_class);
        unregister_chrdev_region(mdev.dev_num, 1);
        return -1;
    }

    cdev_init(&mdev.m_cdev, &snake_fops);
    if (cdev_add(&mdev.m_cdev, mdev.dev_num, 1) < 0) {
        pr_err("%s: Failed to add cdev\n", DRIVER_NAME);
        device_destroy(mdev.m_class, mdev.dev_num);
        class_destroy(mdev.m_class);
        unregister_chrdev_region(mdev.dev_num, 1);
        return -1;
    }

    spi_register_driver(&snake_spi_driver);

    pr_info("%s: /dev/%s ready\n", DRIVER_NAME, DEVICE_NAME);
    return 0;
}

static void __exit snake_exit(void)
{
    spi_unregister_driver(&snake_spi_driver);
    cdev_del(&mdev.m_cdev);
    device_destroy(mdev.m_class, mdev.dev_num);
    class_destroy(mdev.m_class);
    unregister_chrdev_region(mdev.dev_num, 1);
    pr_info("%s: exit done\n", DRIVER_NAME);
}

module_init(snake_init);
module_exit(snake_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("TRAN QUANG LUAN");
MODULE_DESCRIPTION("ILI9341 SPI Driver for Snake Game");
MODULE_VERSION("1.0");