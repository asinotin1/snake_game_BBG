#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/of.h>

/* ------------------------------------------------------------------ */
/* Defines                                                             */
/* ------------------------------------------------------------------ */
#define DRIVER_NAME     "button_driver"
#define DEVICE_NAME     "my_button_device"
#define CLASS_NAME      "my_class"

#define KEY_UP          'U'
#define KEY_DOWN        'D'
#define KEY_LEFT        'L'
#define KEY_RIGHT       'R'
#define KEY_ENTER       'E'

/* ------------------------------------------------------------------ */
/* Global variables                                                    */
/* ------------------------------------------------------------------ */

/* GPIO descriptors */
static struct gpio_desc *btn_up, *btn_down, *btn_left, *btn_right, *btn_enter;

/* IRQ numbers */
static int irq_btn_up, irq_btn_down, irq_btn_left, irq_btn_right, irq_btn_enter;


/* Key codes - dùng làm dev_id cho IRQ handler */
static char key_up    = KEY_UP;
static char key_down  = KEY_DOWN;
static char key_left  = KEY_LEFT;
static char key_right = KEY_RIGHT;
static char key_enter = KEY_ENTER;

static char         last_button = 0;
static bool         check  = false;
static DECLARE_WAIT_QUEUE_HEAD(my_queue);


typedef struct {
    dev_t           dev_num;
    struct class   *m_class;
    struct cdev     m_cdev;
} m_dev_t;

static m_dev_t mdev;

static irqreturn_t btn_irq_handler(int irq, void *dev_id)
{
    last_button     = *(char *)dev_id; /* lấy key code từ dev_id */
    check = true;
    pr_info("button pressed: %c\n", last_button);
    wake_up_interruptible(&my_queue);      /* đánh thức process đang read() */
    return IRQ_HANDLED;
}


static int btn_open(struct inode *inode, struct file *file)
{
    pr_info("%s: open\n", DRIVER_NAME);
    return 0;
}

static int btn_release(struct inode *inode, struct file *file)
{
    pr_info("%s: close\n", DRIVER_NAME);
    return 0;
}

static ssize_t btn_read(struct file *filp, char __user *user_buf,
                        size_t size, loff_t *offset)
{
    /* Nếu non-blocking và không có phím thì trả về ngay */
    if (!check && (filp->f_flags & O_NONBLOCK))
        return -EAGAIN;

    /* Block cho đến khi có phím nhấn */
    wait_event_interruptible(my_queue, check);

    check = false;

    if (copy_to_user(user_buf, &last_button, 1))
        return -1;

    return 1;
}
static struct file_operations btn_fops = {
    .owner   = THIS_MODULE,
    .open    = btn_open,
    .release = btn_release,
    .read    = btn_read,
};



static int btn_probe(struct platform_device *pdev)
{
    struct device *dev = &pdev->dev;
    int ret;

    pr_info("%s: probe called\n", DRIVER_NAME);

    /* Get GPIOs từ DTS */
    btn_up    = gpiod_get(dev, "button_up",    GPIOD_IN);
    btn_down  = gpiod_get(dev, "button_down",  GPIOD_IN);
    btn_left  = gpiod_get(dev, "button_left",  GPIOD_IN);
    btn_right = gpiod_get(dev, "button_right", GPIOD_IN);
    btn_enter = gpiod_get(dev, "button_enter", GPIOD_IN);

    if (IS_ERR(btn_up) || IS_ERR(btn_down) || IS_ERR(btn_left) ||IS_ERR(btn_right) || IS_ERR(btn_enter)) {
        pr_err("%s: Failed to get GPIOs\n", DRIVER_NAME);
        return -1;
    }

    /* Debounce 300ms */
    gpiod_set_debounce(btn_up,    300);
    gpiod_set_debounce(btn_down,  300);
    gpiod_set_debounce(btn_left,  300);
    gpiod_set_debounce(btn_right, 300);
    gpiod_set_debounce(btn_enter, 300);

    /* Chuyển GPIO sang IRQ number */
    irq_btn_up    = gpiod_to_irq(btn_up);
    irq_btn_down  = gpiod_to_irq(btn_down);
    irq_btn_left  = gpiod_to_irq(btn_left);
    irq_btn_right = gpiod_to_irq(btn_right);
    irq_btn_enter = gpiod_to_irq(btn_enter);

    /* Đăng ký IRQ handler - falling edge (nhấn xuống) */
    ret  = request_irq(irq_btn_up,    btn_irq_handler, IRQF_TRIGGER_FALLING, "btn_up",    &key_up);
    ret |= request_irq(irq_btn_down,  btn_irq_handler, IRQF_TRIGGER_FALLING, "btn_down",  &key_down);
    ret |= request_irq(irq_btn_left,  btn_irq_handler, IRQF_TRIGGER_FALLING, "btn_left",  &key_left);
    ret |= request_irq(irq_btn_right, btn_irq_handler, IRQF_TRIGGER_FALLING, "btn_right", &key_right);
    ret |= request_irq(irq_btn_enter, btn_irq_handler, IRQF_TRIGGER_FALLING, "btn_enter", &key_enter);

    if (ret) {
        pr_err("%s: Failed to request IRQs\n", DRIVER_NAME);
        return ret;
    }

    return 0;
}

static int btn_remove(struct platform_device *pdev)
{
    pr_info("%s: remove called\n", DRIVER_NAME);

    /* Giải phóng IRQ và GPIO */
    free_irq(irq_btn_up,    &key_up);
    free_irq(irq_btn_down,  &key_down);
    free_irq(irq_btn_left,  &key_left);
    free_irq(irq_btn_right, &key_right);
    free_irq(irq_btn_enter, &key_enter);

    gpiod_put(btn_up);
    gpiod_put(btn_down);
    gpiod_put(btn_left);
    gpiod_put(btn_right);
    gpiod_put(btn_enter);

    pr_info("%s: remove done\n", DRIVER_NAME);
    return 0;
}



static const struct of_device_id btn_of_match[] = {
    { .compatible = "button_game" },
    { }
};
MODULE_DEVICE_TABLE(of, btn_of_match);

static struct platform_driver button_driver = {
    .probe  = btn_probe,
    .remove = btn_remove,
    .driver = {
        .name           = DRIVER_NAME,
        .of_match_table = of_match_ptr(btn_of_match),
    },
};


static int __init btn_init(void)
{
    if (alloc_chrdev_region(&mdev.dev_num, 0, 1, "my_cdev") < 0) {
        pr_err("%s: Failed to allocate chrdev region\n", DRIVER_NAME);
        return -1;
    }

    mdev.m_class = class_create(THIS_MODULE, CLASS_NAME);
    if (mdev.m_class == NULL) {
        pr_err("%s: Failed to create class\n", DRIVER_NAME);
        unregister_chrdev_region(mdev.dev_num, 1);
        return -1;
    }

    if (device_create(mdev.m_class, NULL, mdev.dev_num,NULL, DEVICE_NAME) == NULL) {
        pr_err("%s: Failed to create device\n", DRIVER_NAME);
        class_destroy(mdev.m_class);
        unregister_chrdev_region(mdev.dev_num, 1);
        return -1;
    }

    cdev_init(&mdev.m_cdev, &btn_fops);
    if (cdev_add(&mdev.m_cdev, mdev.dev_num, 1) < 0) {
        pr_err("%s: Failed to add cdev\n", DRIVER_NAME);
        device_destroy(mdev.m_class, mdev.dev_num);
        class_destroy(mdev.m_class);
        unregister_chrdev_region(mdev.dev_num, 1);
        return -1;
    }

    platform_driver_register(&button_driver);
    pr_info("%s: /dev/%s ready\n", DRIVER_NAME, DEVICE_NAME);
    return 0;
}

static void __exit btn_exit(void)
{
    platform_driver_unregister(&button_driver);
    cdev_del(&mdev.m_cdev);
    device_destroy(mdev.m_class, mdev.dev_num);
    class_destroy(mdev.m_class);
    unregister_chrdev_region(mdev.dev_num, 1);
    pr_info("%s: exit done\n", DRIVER_NAME);
}

module_init(btn_init);
module_exit(btn_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("TRAN QUANG LUAN");
MODULE_DESCRIPTION("Button Driver for Snake Game");
MODULE_VERSION("1.0");