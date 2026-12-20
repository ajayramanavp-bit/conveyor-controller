#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <errno.h>

#define SIMULATE_JAM 0
#define SIMULATE_ESTOP 0



enum package_type {
    LIGHT,
    MEDIUM,
    HEAVY,
    INVALID_PACKAGE
};

static enum package_type classify_package(int weight)
{
    if (weight <= 0)
    {
        return INVALID_PACKAGE;
    }
    else if (weight < 500)
    {
        return LIGHT;
    }
    else if (weight < 1500)
    {
        return MEDIUM;
    }
    else
    {
        return HEAVY;
    }
}

enum conveyor_state {
    IDLE,
    RUNNING,
    JAM,
    RECOVERING,
    ESTOPPED
};

static enum conveyor_state state = IDLE;

enum sensor_event {
    PACKAGE_ARRIVED,
    PACKAGE_DELIVERED,
    JAM_DETECTED,
    PATH_CLEARED,
    RESET_REQUESTED,
    ESTOP_PRESSED,
    ESTOP_RELEASED
};

struct sensor_message {
    enum sensor_event event;
    int weight;
};


K_MSGQ_DEFINE(watchdog_queue, sizeof(enum sensor_event), 10, 1);

K_MSGQ_DEFINE(event_queue, sizeof(struct sensor_message), 10, 1);

static void send_event(enum sensor_event event, int weight)
{
    struct sensor_message msg;

    msg.event = event;
    msg.weight = weight;

    k_msgq_put(&event_queue, &msg, K_FOREVER);
}

void package_arrived(int weight)
{
    if (state == IDLE)
    {
        enum package_type type = classify_package(weight);

        printk("[SENSOR] Package weight: %d grams\n", weight);

        switch (type)
        {
            case LIGHT:
                printk("[CLASSIFICATION] LIGHT\n");
                printk("[SORTING] Route to Lane A\n");
                break;

            case MEDIUM:
                printk("[CLASSIFICATION] MEDIUM\n");
                printk("[SORTING] Route to Lane B\n");
                break;

            case HEAVY:
                printk("[CLASSIFICATION] HEAVY\n");
                printk("[SORTING] Route to Lane C\n");
                break;

            case INVALID_PACKAGE:
                printk("[ERROR] Invalid package weight\n");
                return;
        }

        state = RUNNING;

        printk("[MOTOR] Motor ON\n");
        printk("[STATE] RUNNING\n");

        enum sensor_event event = PACKAGE_ARRIVED;

        k_msgq_put(&watchdog_queue, &event, K_FOREVER);
    }
}

void package_delivered(void)
{
    if (state == RUNNING)
    {
        state = IDLE;

        printk("[SENSOR] Package delivered\n");
        printk("[MOTOR] Motor OFF\n");
        printk("[STATE] IDLE\n");

        enum sensor_event event = PACKAGE_DELIVERED;

        k_msgq_put(&watchdog_queue, &event, K_FOREVER);
    }
}


void sensor_thread(void *a, void *b, void *c)
{
    int jam_pending = SIMULATE_JAM;
    int estop_pending = SIMULATE_ESTOP;

    int weights[] = {250, 800, 2000, 450, 1200, 3000};
    int index = 0;

    while (1)
    {
        k_msleep(2000);

        int weight = weights[index];

        printk("[SENSOR] Package arrived: %d grams\n", weight);

        send_event(PACKAGE_ARRIVED, weight);

        index++;

        if (index >= 6)
        {
            index = 0;
        }

        if (estop_pending == 1)
        {
            estop_pending = 0;

            k_msleep(1000);

            printk("[TEST] Emergency button pressed\n");

            send_event(ESTOP_PRESSED, 0);

            k_msleep(1000);

            printk("[TEST] Attempting early reset\n");

            send_event(RESET_REQUESTED, 0);

            k_msleep(4000);

            printk("[TEST] Emergency button released\n");

            send_event(ESTOP_RELEASED, 0);

            k_msleep(1000);

            printk("[TEST] Operator requested reset\n");

            send_event(RESET_REQUESTED, 0);

            continue;
        }

        k_msleep(3000);

        if (jam_pending == 1)
        {
            printk("[TEST] Exit sensor signal missing\n");

            jam_pending = 0;

            k_msleep(4000);

            printk("[TEST] Obstruction removed\n");

            send_event(PATH_CLEARED, 0);

            k_msleep(1000);

            printk("[TEST] Operator pressed reset\n");

            send_event(RESET_REQUESTED, 0);

            continue;
        }

        printk("[SENSOR] Sending delivery event\n");

        send_event(PACKAGE_DELIVERED, 0);
    }
}

K_THREAD_DEFINE(sensor_tid, 1024,
                sensor_thread,
                NULL, NULL, NULL,
                5, 0, 0);

void watchdog_thread(void *a, void *b, void *c)
{
    enum sensor_event event;

    while (1)
    {
        k_msgq_get(&watchdog_queue, &event, K_FOREVER);

        if (event == PACKAGE_ARRIVED)
        {
            printk("[WATCHDOG] Monitoring started\n");

            int result = k_msgq_get(&watchdog_queue,&event,K_SECONDS(5) );

            if (result == -EAGAIN)
            {
                printk("[WATCHDOG] Delivery timeout\n");

                event = JAM_DETECTED;

                send_event(event, 0);
            }
            else if (result == 0 && event == PACKAGE_DELIVERED)
            {
                printk("[WATCHDOG] Package delivered safely\n");


            }
            else if (result == 0 && event == ESTOP_PRESSED)
            {
                printk("[WATCHDOG] Monitoring cancelled\n");
            }
        }
    }
}

K_THREAD_DEFINE(watchdog_tid, 1024,
                watchdog_thread,
                NULL, NULL, NULL,
                4, 0, 0);


int main(void)
{
    struct sensor_message msg;
    enum sensor_event event;
    int stop_held = 0;

    printk("SortLine RTOS Controller Started\n");
    printk("[STATE] IDLE\n");

    while (1)
    {
        if (k_msgq_get(&event_queue, &msg, K_FOREVER) == 0)
        {
            event = msg.event;

            switch (event)
            {
                case PACKAGE_ARRIVED:
                    package_arrived(msg.weight);
                    break;

                case PACKAGE_DELIVERED:
                    package_delivered();
                    break;

                case JAM_DETECTED:

                     if (state == RUNNING)
                         {
                            state = JAM;

                            printk("[FAULT] JAM DETECTED\n");
                            printk("[MOTOR] Motor OFF\n");
                            printk("[STATE] JAM\n");
                        }

                            break; 
                case PATH_CLEARED:

                     if (state == JAM)
                         {
                            state = RECOVERING;

                            printk("[RECOVERY] Obstruction cleared\n");
                            printk("[STATE] RECOVERING\n");
                            printk("[RECOVERY] Waiting for reset\n");
                        }

                    break;

                case RESET_REQUESTED:

                     if (stop_held == 1)
                        {
                            printk("[WARNING] Reset rejected\n");
                            printk("[WARNING] Emergency button still pressed\n");
                        }
                    else if (state == RECOVERING)
                        {
                            state = IDLE;

                            printk("[RECOVERY] Reset successful\n");
                            printk("[STATE] IDLE\n");
                        }

                    break;

                case ESTOP_PRESSED:

                    stop_held = 1;

                    printk("[EMERGENCY] Emergency stop activated\n");
                    printk("[MOTOR] Motor OFF\n");

                    if (state == RUNNING)
                    {
                        k_msgq_put(&watchdog_queue, &event, K_FOREVER);
                    }

                    if (state != JAM)
                    {
                        state = ESTOPPED;
                        printk("[STATE] ESTOPPED\n");
                    }

                    break;

                case ESTOP_RELEASED:

                    stop_held = 0;

                    printk("[EMERGENCY] Button released\n");

                    if (state == ESTOPPED)
                    {
                        state = RECOVERING;

                        printk("[STATE] RECOVERING\n");
                        printk("[RECOVERY] Waiting for manual reset\n");
                    }

                    break;              

                default:
                    break;
            }
        }
    }

    return 0;
}