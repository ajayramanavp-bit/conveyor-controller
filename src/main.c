#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <errno.h>
#include <stdbool.h>

/* GPIO pin assignments */

#define MOTOR_PIN 12
#define GATE_B_PIN 13
#define FAULT_PIN 14
#define GATE_C_PIN 15

static const struct device *const gpio_d =
    DEVICE_DT_GET(DT_NODELABEL(gpiod));

/* Conveyor states */

enum conveyor_state {
    IDLE,
    RUNNING,
    JAM,
    ESTOPPED,
    RECOVERING
};

/* Package classification */

enum package_type {
    LIGHT,
    MEDIUM,
    HEAVY,
    INVALID_PACKAGE
};

/* Controller events */

enum sensor_event {
    PACKAGE_ARRIVED,
    PACKAGE_DELIVERED,
    JAM_DETECTED,
    PATH_CLEARED,
    ESTOP_PRESSED,
    ESTOP_RELEASED,
    RESET_REQUESTED,
    DEMO_DONE
};

/* Message structure */

struct sensor_message {
    enum sensor_event event;
    int id;
    int weight;
};

/* RTOS message queues */

K_MSGQ_DEFINE(event_queue,
              sizeof(struct sensor_message), 10, 4);

K_MSGQ_DEFINE(watchdog_queue,
              sizeof(struct sensor_message), 10, 4);

/* Weight classification */

static enum package_type classify_package(int weight)
{
    if (weight <= 0)
        return INVALID_PACKAGE;

    if (weight < 500)
        return LIGHT;

    if (weight < 1500)
        return MEDIUM;

    return HEAVY;
}

/* GPIO initialization */

static int init_gpio(void)
{
    if (!device_is_ready(gpio_d))
        return -ENODEV;

    for (int pin = MOTOR_PIN; pin <= GATE_C_PIN; pin++)
    {
        int rc = gpio_pin_configure(
            gpio_d, pin, GPIO_OUTPUT_INACTIVE);

        if (rc < 0)
            return rc;
    }

    return 0;
}

/* Motor, sorting gates and fault indicator */

static int update_gpio(enum conveyor_state state,
                       enum package_type type)
{
    bool motor = state == RUNNING;

    bool gate_b = motor && type == MEDIUM;

    bool gate_c = motor && type == HEAVY;

    bool fault = state != IDLE && state != RUNNING;

    if ((!motor &&
         gpio_pin_set(gpio_d, MOTOR_PIN, 0) < 0) ||

        gpio_pin_set(gpio_d, GATE_B_PIN, gate_b) < 0 ||

        gpio_pin_set(gpio_d, GATE_C_PIN, gate_c) < 0 ||

        gpio_pin_set(gpio_d, FAULT_PIN, fault) < 0 ||

        (motor &&
         gpio_pin_set(gpio_d, MOTOR_PIN, 1) < 0))
    {
        (void)gpio_pin_set(gpio_d, MOTOR_PIN, 0);

        return -EIO;
    }

    printk("[GPIO] motor=%d B=%d C=%d fault=%d\n",
           motor, gate_b, gate_c, fault);

    return 0;
}

/* Send messages to controller */

static void send_event(enum sensor_event event,
                       int id, int weight)
{
    struct sensor_message msg = {
        event, id, weight
    };

    k_msgq_put(&event_queue, &msg, K_FOREVER);
}

/* Sensor simulation thread */

static void sensor_thread(void *a, void *b, void *c)
{
    const int weights[] = {
        250, 800, 2000, 1700,
        300, 450, 1200, 3000
    };

    for (int id = 1; id <= 8; id++)
    {
        k_msleep(500);

        send_event(PACKAGE_ARRIVED,
                   id, weights[id - 1]);

        /* Package 4: Simulate conveyor jam */

        if (id == 4)
        {
            k_msleep(6000);

            send_event(RESET_REQUESTED, id, 0);

            k_msleep(500);

            send_event(PATH_CLEARED, id, 0);
        }

        /* Package 5: Simulate emergency stop */

        else if (id == 5)
        {
            k_msleep(1000);

            send_event(ESTOP_PRESSED, id, 0);

            k_msleep(500);

            send_event(RESET_REQUESTED, id, 0);

            k_msleep(4500);

            send_event(ESTOP_RELEASED, id, 0);
        }

        /* Normal package delivery */

        else
        {
            k_msleep(1500);

            send_event(PACKAGE_DELIVERED, id, 0);

            continue;
        }

        /* Manual reset after fault clearance */

        k_msleep(500);

        send_event(RESET_REQUESTED, id, 0);
    }

    k_msleep(500);

    send_event(DEMO_DONE, 0, 0);
}

/* Watchdog thread */

static void watchdog_thread(void *a, void *b, void *c)
{
    struct sensor_message msg;

    while (1)
    {
        k_msgq_get(&watchdog_queue,
                   &msg, K_FOREVER);

        if (msg.event != PACKAGE_ARRIVED)
            continue;

        int id = msg.id;

        int rc = k_msgq_get(&watchdog_queue,
                            &msg, K_SECONDS(5));

        if (rc == -EAGAIN)
        {
            printk("[WATCHDOG] Timeout #%d\n", id);

            send_event(JAM_DETECTED, id, 0);
        }

        else if (rc == 0 &&
                 msg.event == ESTOP_PRESSED)
        {
            printk("[WATCHDOG] Cancelled #%d\n", id);
        }

        else if (rc == 0 &&
                 msg.event == PACKAGE_DELIVERED)
        {
            printk("[WATCHDOG] Delivered safely #%d\n",
                   id);
        }
    }
}

/* RTOS thread creation */

K_THREAD_DEFINE(sensor_tid, 1536,
                sensor_thread,
                NULL, NULL, NULL,
                5, 0, 0);

K_THREAD_DEFINE(watchdog_tid, 1536,
                watchdog_thread,
                NULL, NULL, NULL,
                4, 0, 0);

/* Main controller */

int main(void)
{
    enum conveyor_state state = IDLE;

    enum package_type type = INVALID_PACKAGE;

    const char *names[] = {
        "IDLE",
        "RUNNING",
        "JAM",
        "ESTOPPED",
        "RECOVERING"
    };

    const char *classes[] = {
        "LIGHT",
        "MEDIUM",
        "HEAVY"
    };

    /* Production statistics */

    int bins[3] = {0};

    int active = 0;
    int jams = 0;
    int stops = 0;
    int rejected = 0;

    bool held = false;

    struct sensor_message msg;

    /* Initialize GPIO */

    if (init_gpio() < 0)
    {
        printk("[ERROR] GPIO initialization failed\n");

        return 1;
    }

    printk("SortLine RTOS Controller Started\n");
    printk("[STATE] IDLE\n");

    while (1)
    {
        k_msgq_get(&event_queue, &msg, K_FOREVER);

        bool notify_watchdog = false;

        switch (msg.event)
        {
            case PACKAGE_ARRIVED:

                if (state != IDLE || held)
                    continue;

                type = classify_package(msg.weight);

                if (type == INVALID_PACKAGE)
                {
                    printk("[ERROR] Invalid weight\n");

                    continue;
                }

                active = msg.id;

                state = RUNNING;

                notify_watchdog = true;

                printk("[SORT] #%d %d g %s -> Lane %c\n",
                       active,
                       msg.weight,
                       classes[type],
                       'A' + type);

                break;

            case PACKAGE_DELIVERED:

                if (state != RUNNING ||
                    msg.id != active)
                    continue;

                bins[type]++;

                state = IDLE;

                notify_watchdog = true;

                break;

            case JAM_DETECTED:

                if (state != RUNNING ||
                    msg.id != active)
                    continue;

                jams++;

                state = JAM;

                break;

            case PATH_CLEARED:

                if (state != JAM)
                    continue;

                state = held ? ESTOPPED : RECOVERING;

                break;

            case ESTOP_PRESSED:

                if (held)
                    continue;

                held = true;

                stops++;

                notify_watchdog = state == RUNNING;

                if (state != JAM)
                    state = ESTOPPED;

                break;

            case ESTOP_RELEASED:

                held = false;

                if (state == ESTOPPED)
                    state = RECOVERING;

                break;

            case RESET_REQUESTED:

                if (held || state != RECOVERING)
                {
                    rejected++;

                    printk("[WARNING] Reset rejected\n");

                    continue;
                }

                state = IDLE;

                printk("[RECOVERY] Reset successful\n");

                break;

            case DEMO_DONE:

                printk("[STATS] A=%d B=%d C=%d jams=%d stops=%d\n",
                       bins[0],
                       bins[1],
                       bins[2],
                       jams,
                       stops);

                if (bins[0] == 2 &&
                    bins[1] == 2 &&
                    bins[2] == 2 &&
                    jams == 1 &&
                    stops == 1 &&
                    rejected == 2 &&
                    state == IDLE &&
                    !held)
                {
                    printk("[TEST] PASS\n");

                    return 0;
                }

                printk("[TEST] FAIL\n");

                return 1;
        }

        /* Apply GPIO outputs */

        if (update_gpio(state, type) < 0)
        {
            printk("[ERROR] GPIO write failed\n");

            return 1;
        }

        /* Notify watchdog */

        if (notify_watchdog)
        {
            k_msgq_put(&watchdog_queue,
                       &msg, K_FOREVER);
        }

        printk("[STATE] %s\n", names[state]);
    }
}