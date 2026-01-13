#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/timer.h>
#include <linux/list.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/jiffies.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/poll.h>
#include <linux/sched.h>

MODULE_DESCRIPTION("Timer");
MODULE_AUTHOR("Sadman Kabir");
MODULE_LICENSE("GPL");

#define DEV_PATH "/dev/mytimer"
#define MAJOR_NUM 61
#define BUFFER_SIZE 256
#define PROC_NAME "mytimer"
static int MAX_TIMERS = 1;
static unsigned long module_load_time;

struct timer_info {
    struct timer_list timer;
    char message[128];
    int original_time;
    int time_left;
    unsigned long start_time;
    pid_t pid;                 // storing pid of process, from userspace command
    char comm[TASK_COMM_LEN];  // command name of the process ./ktimer
    struct list_head list;
};

static struct list_head timers_head;
static int active_timer_count = 0;
static char kernel_buffer[BUFFER_SIZE] = {0};
static bool updated_message = false;
static struct proc_dir_entry *proc_entry;
static struct fasync_struct *fasync_queue;

void timer_expired(struct timer_list *t) {
    struct timer_info *info = from_timer(info, t, timer);
    
    // printk(KERN_ALERT "%s\n", info->message);
    
    // sending sigio
    if (fasync_queue) {
        kill_fasync(&fasync_queue, SIGIO, POLL_IN);
        //when called, sends sigio to all registered processes w/ PID
    }
    
    list_del(&info->list);
    kfree(info);
    active_timer_count--;
}

static bool list_requested = false;

static int mytimer_proc_read(struct seq_file *m, void *v) {
    struct timer_info *entry;
    unsigned long msec;
    
    msec = (jiffies - module_load_time) * 1000 / HZ;
    
    seq_printf(m, "[MODULE_NAME]: mytimer\n");
    seq_printf(m, "[MSEC]: %lu\n", msec);
    
    //get all active timers
    list_for_each_entry(entry, &timers_head, list) {
        unsigned long elapsed = jiffies - entry->start_time;
        int elapsed_seconds = (int)(elapsed / HZ);
        
        entry->time_left = entry->original_time - elapsed_seconds;
        if (entry->time_left < 0) {
            entry->time_left = 0;
        }
        
        seq_printf(m, "[PID]: %d\n", entry->pid);
        seq_printf(m, "[CMD]: %s\n", entry->comm);
        seq_printf(m, "[SEC]: %d\n", entry->time_left);
    }
    
    return 0;
}

static int mytimer_proc_open(struct inode *inode, struct file *file) {
    return single_open(file, mytimer_proc_read, NULL);
}

static const struct file_operations mytimer_proc_fops = {
    .owner = THIS_MODULE,
    .open = mytimer_proc_open,
    .read = seq_read,
    .llseek = seq_lseek,
    .release = single_release,
};

static int mytimer_fasync(int fd, struct file *filep, int mode) {
        // registers, removes process from receiving SIGIO notifs.
    return fasync_helper(fd, filep, mode, &fasync_queue);
}


//onwrite handling from userspace
static ssize_t mytimer_onwrite(struct file *filep, const char *buffer, size_t len, loff_t *offset) {
    char cmd_buffer[BUFFER_SIZE];
    char message[128];
    char operation[8];
    int seconds, count;
    struct timer_info *entry, *new_timer, *tmp;
    bool updated = false;

    if (len <= 0 || len > BUFFER_SIZE) {
        return -EINVAL;
    }

    if (copy_from_user(cmd_buffer, buffer, len)) {
        return -EFAULT;
    }

    cmd_buffer[len] = '\0';

    if (sscanf(cmd_buffer, "%s %d %127[^\n]", operation, &seconds, message) == 3 && strcmp(operation, "-s") == 0) {
        list_for_each_entry(entry, &timers_head, list) {
            if (strncmp(entry->message, message, sizeof(entry->message)) == 0) {
                entry->original_time = seconds;
                entry->time_left = seconds;
                entry->start_time = jiffies;
                mod_timer(&entry->timer, jiffies + seconds * HZ);
                updated = true;
                break;
            }
        }

        if (updated) {
            snprintf(kernel_buffer, sizeof(kernel_buffer), "Timer '%s' was updated!\n", message);
            updated_message = true;
            return len;
        }

        if (active_timer_count >= MAX_TIMERS) {
            return -EBUSY;
        }

        new_timer = kmalloc(sizeof(struct timer_info), GFP_KERNEL);
        if (!new_timer) {
            return -ENOMEM;
        }

        snprintf(new_timer->message, sizeof(new_timer->message), "%s", message);
        new_timer->original_time = seconds;
        new_timer->time_left = seconds;
        new_timer->start_time = jiffies;
        
        //storing pid and command name from process
        new_timer->pid = current->pid;
        strncpy(new_timer->comm, current->comm, TASK_COMM_LEN);

        timer_setup(&new_timer->timer, timer_expired, 0);
        mod_timer(&new_timer->timer, jiffies + seconds * HZ);
        list_add_tail(&new_timer->list, &timers_head);
        active_timer_count++;

        list_requested = false;
        return len;
    } 
    else if (sscanf(cmd_buffer, "%s", operation) == 1 && strcmp(operation, "-l") == 0) {
        list_requested = true;
        return len;
    }
    else if (sscanf(cmd_buffer, "%s %d", operation, &count) == 2 && strcmp(operation, "-m") == 0) {
        MAX_TIMERS = count;
        return len;
    }
    else if (sscanf(cmd_buffer, "%s", operation) == 1 && strcmp(operation, "-r") == 0) {
        //deleting all timers on -r
        list_for_each_entry_safe(entry, tmp, &timers_head, list) {
            del_timer_sync(&entry->timer);
            list_del(&entry->list);
            kfree(entry);
            active_timer_count--;
        }
        return len;
    }

    return -EINVAL;
}


/*

onread, using two flags to designate dfferent read requirements, mainly for -l and -s on update.
other reads are handled without extra handing.

*/
static ssize_t mytimer_onread(struct file *filep, char *buffer, size_t len, loff_t *offset) {
    struct timer_info *entry;
    int bytes_written = 0;

    if (updated_message) {
        if (copy_to_user(buffer, kernel_buffer, strlen(kernel_buffer) + 1)) {
            return -EFAULT;
        }
        updated_message = false;
        return strlen(kernel_buffer) + 1;
    }

    if (list_requested) {
        if (active_timer_count == 0) {
            list_requested = false;
            return 0;
        }

        list_for_each_entry(entry, &timers_head, list) {
            unsigned long elapsed = jiffies - entry->start_time;
            int elapsed_seconds = (int)(elapsed / HZ);

            entry->time_left = entry->original_time - elapsed_seconds;
            if (entry->time_left < 0) {
                entry->time_left = 0;
            }

            int ret = snprintf(kernel_buffer + bytes_written, BUFFER_SIZE - bytes_written,
                               "%s %d\n", entry->message, entry->time_left);
            if (ret < 0) {
                return -EINVAL;
            }
            bytes_written += ret;
        }

        if (copy_to_user(buffer, kernel_buffer, bytes_written)) {
            return -EFAULT;
        }

        list_requested = false;
        return bytes_written;
    }
    else {
        return 0;
    }
}

struct file_operations fops = {
    .owner = THIS_MODULE,
    .write = mytimer_onwrite,
    .read = mytimer_onread,
    .fasync = mytimer_fasync,
};

static int __init mytimer_init(void) {
    int result;
    INIT_LIST_HEAD(&timers_head);
    active_timer_count = 0;
    module_load_time = jiffies;

    result = register_chrdev(MAJOR_NUM, DEV_PATH, &fops);
    if (result < 0) {
        return result;
    }
    //creating procfs entry
    proc_entry = proc_create(PROC_NAME, 0444, NULL, &mytimer_proc_fops);
    if (!proc_entry) {
        unregister_chrdev(MAJOR_NUM, DEV_PATH);
        return -ENOMEM;
    }

    return 0;
}

static void __exit mytimer_exit(void) {
    struct timer_info *entry, *tmp;
    
    // removing
    remove_proc_entry(PROC_NAME, NULL);
    
    // cleaning fasync
    if (fasync_queue) {
        fasync_helper(-1, NULL, 0, &fasync_queue);
    }
    //freeing timers
    list_for_each_entry_safe(entry, tmp, &timers_head, list) {
        del_timer_sync(&entry->timer);
        kfree(entry);
    }

    unregister_chrdev(MAJOR_NUM, DEV_PATH);
}

module_init(mytimer_init);
module_exit(mytimer_exit);