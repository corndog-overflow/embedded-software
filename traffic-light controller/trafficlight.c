#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/gpio.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/version.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/cdev.h>
#include <linux/device.h>

#define GPIO_RED    67
#define GPIO_YELLOW 68
#define GPIO_GREEN  44
#define BTN0        26
#define BTN1         46
#define DEFAULT_CYCLE_MS 1000

#define DEVICE_NAME "mytraffic"
#define MAJOR_NUM 61
#define MINOR_NUM 0

typedef enum { NORMAL, FLASHING_RED, FLASHING_YELLOW, LIGHT_CHECK } traffic_mode_t;

static struct timer_list traffic_timer;
static traffic_mode_t mode = NORMAL;
static int cycles = 0;
static int cycle_duration_ms = DEFAULT_CYCLE_MS;
static int button_pressed = 0;
static int pedestrian_present = 0;
static int btn0_state = 0;
static int btn1_state = 0;
static int both_buttons_pressed = 0;

static struct cdev char_dev;
static struct class *traf_clas;

static const char *get_mode_name(traffic_mode_t mode) {
    switch (mode) {
        case NORMAL: return "normal";
        case FLASHING_RED: return "flashing-red";
        case FLASHING_YELLOW: return "flashing-yellow";
        case LIGHT_CHECK: return "light-check";
        default: return "unknown";
    }
}

static ssize_t lights_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
    char status[128];
    int len;

    len = snprintf(status, sizeof(status),
                   "Mode: %s\nCycle Freq: %d Hz\nLights: red %s, yellow %s, green %s\nPedestrian present?: %s\n",
                   get_mode_name(mode),
                   1000 / cycle_duration_ms,
                   gpio_get_value(GPIO_RED) ? "on" : "off",
                   gpio_get_value(GPIO_YELLOW) ? "on" : "off",
                   gpio_get_value(GPIO_GREEN) ? "on" : "off",
                   pedestrian_present ? "present" : "not present");

    if (*ppos >= len) {
        return 0;
    }

    if (copy_to_user(buf, status, len)) {
        return -EFAULT;
    }

    *ppos += len;
    return len;
}

static ssize_t traffic_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    char input[2];
    int new_freq;

    if (count > 1) {
        if (copy_from_user(input, buf, 1)) {
            return -EFAULT;
        }
        input[1] = '\0';
        if (kstrtoint(input, 10, &new_freq) == 0 && new_freq >= 1 && new_freq <= 9) {
            cycle_duration_ms = 1000 / new_freq;
        }
    }
    return count;
}

static struct file_operations fops = {
    .owner = THIS_MODULE,
    .read = lights_read,
    .write = traffic_write,
};

static void set_lights(void)
{
    if (mode != LIGHT_CHECK) {
        gpio_set_value(GPIO_RED, 0);
        gpio_set_value(GPIO_YELLOW, 0);
        gpio_set_value(GPIO_GREEN, 0);
    }

    switch (mode) {
        case NORMAL:
            if (pedestrian_present && cycles >= 4 && cycles < 9) {
                gpio_set_value(GPIO_RED, 1);
                gpio_set_value(GPIO_YELLOW, 1); 
            } else if (cycles < 3) {
                gpio_set_value(GPIO_GREEN, 1);
            } else if (cycles >= 3 && cycles < 4) {
                gpio_set_value(GPIO_YELLOW, 1);
            } else if (cycles >= 4 && cycles < 6) {
                gpio_set_value(GPIO_RED, 1);
            }
            break;
        case FLASHING_RED:
            gpio_set_value(GPIO_RED, cycles % 2);
            break;
        case FLASHING_YELLOW:
            gpio_set_value(GPIO_YELLOW, cycles % 2);
            break;
        case LIGHT_CHECK:
            gpio_set_value(GPIO_RED, 1);
            gpio_set_value(GPIO_YELLOW, 1);
            gpio_set_value(GPIO_GREEN, 1);
            break;
    }
}

static void traffic_timer_callback(struct timer_list *t)
{
    int current_btn0 = gpio_get_value(BTN0);
    int current_btn1 = gpio_get_value(BTN1);
    
    if (current_btn0 && current_btn1) {
        if (!both_buttons_pressed) {
            both_buttons_pressed = 1;
            if (mode != LIGHT_CHECK) {
                mode = LIGHT_CHECK;
                cycles = 0;
            }
        }
    } else {
        both_buttons_pressed = 0;
        
        if (mode == LIGHT_CHECK && !current_btn0 && !current_btn1) {
            mode = NORMAL;
            cycles = 0;
        }
    }
    
    if (mode != LIGHT_CHECK && current_btn0 && !btn0_state) {
        if (mode == NORMAL) {
            mode = FLASHING_RED;
        } else if (mode == FLASHING_RED) {
            mode = FLASHING_YELLOW;
        } else if (mode == FLASHING_YELLOW) {
            mode = NORMAL;
        }
        cycles = 0;
        pedestrian_present = 0;
    }
    
    if (mode == NORMAL && current_btn1 && !btn1_state) {
        pedestrian_present = 1;
    }
    
    btn0_state = current_btn0;
    btn1_state = current_btn1;

    set_lights();

    if (mode == NORMAL) {
        cycles++;
        if (pedestrian_present && cycles == 9) {
            pedestrian_present = 0;
            cycles = 0;
        } else if (!pedestrian_present && cycles == 6) {
            cycles = 0;
        }
    } else if (mode != LIGHT_CHECK) {
        cycles = (cycles + 1) % 2;
    }

    mod_timer(&traffic_timer, jiffies + msecs_to_jiffies(cycle_duration_ms));
}

static int __init traffic_light_init(void)
{
    int ret;
    dev_t dev_number = MKDEV(MAJOR_NUM, MINOR_NUM);

    if ((ret = gpio_request(GPIO_RED, "gpio_red")) ||
        (ret = gpio_request(GPIO_YELLOW, "gpio_yellow")) ||
        (ret = gpio_request(GPIO_GREEN, "gpio_green")) ||
        (ret = gpio_request(BTN0, "gpio_btn0")) ||
        (ret = gpio_request(BTN1, "gpio_btn1"))) {
        return ret;
    }

    gpio_direction_output(GPIO_RED, 0);
    gpio_direction_output(GPIO_YELLOW, 0);
    gpio_direction_output(GPIO_GREEN, 0);
    gpio_direction_input(BTN0);
    gpio_direction_input(BTN1);

    timer_setup(&traffic_timer, traffic_timer_callback, 0);
    mod_timer(&traffic_timer, jiffies + msecs_to_jiffies(cycle_duration_ms));

    if (register_chrdev_region(dev_number, 1, DEVICE_NAME) < 0) {
        return -1;
    }

    cdev_init(&char_dev, &fops);
    if (cdev_add(&char_dev, dev_number, 1) < 0) {
        unregister_chrdev_region(dev_number, 1);
        return -1;
    }

    traf_clas = class_create(THIS_MODULE, DEVICE_NAME);
    if (IS_ERR(traf_clas)) {
        cdev_del(&char_dev);
        unregister_chrdev_region(dev_number, 1);
        return PTR_ERR(traf_clas);
    }

    if (device_create(traf_clas, NULL, dev_number, NULL, DEVICE_NAME) == NULL) {
        class_destroy(traf_clas);
        cdev_del(&char_dev);
        unregister_chrdev_region(dev_number, 1);
        return -1;
    }

    return 0;
}

static void __exit traffic_light_exit(void)
{
    dev_t dev_number = MKDEV(MAJOR_NUM, MINOR_NUM);

    del_timer_sync(&traffic_timer);

    gpio_set_value(GPIO_RED, 0);
    gpio_set_value(GPIO_YELLOW, 0);
    gpio_set_value(GPIO_GREEN, 0);

    gpio_free(GPIO_RED);
    gpio_free(GPIO_YELLOW);
    gpio_free(GPIO_GREEN);
    gpio_free(BTN0);
    gpio_free(BTN1);

    device_destroy(traf_clas, dev_number);
    class_destroy(traf_clas);
    cdev_del(&char_dev);
    unregister_chrdev_region(dev_number, 1);
}

module_init(traffic_light_init);
module_exit(traffic_light_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Sadman Kabir + Ben Hsu");
MODULE_DESCRIPTION("lab4");