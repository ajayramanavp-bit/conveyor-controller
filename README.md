# SortLine — RTOS-Based Conveyor Sorting Controller

![CI](https://github.com/ajayramanavp-bit/conveyor-controller/actions/workflows/ci.yml/badge.svg)

An embedded firmware project that simulates an industrial conveyor
sorting system using Zephyr RTOS on an STM32F407 microcontroller
emulated through Renode.

## Overview

SortLine classifies packages by weight, controls conveyor and
diverter GPIO outputs, monitors delivery deadlines and handles
fault recovery through an event-driven state machine.

## Technology Stack

| Component | Technology |
|---|---|
| Language | Embedded C |
| RTOS | Zephyr OS 4.5.0 |
| Microcontroller | STM32F407 |
| Processor | ARM Cortex-M4 |
| Emulator | Renode |
| Communication | UART |
| Testing | Python unittest |
| Build System | CMake, Ninja, West |
| CI | GitHub Actions |

## Features

- Three concurrent RTOS threads
- Inter-thread communication using message queues
- Five-state conveyor controller
- Weight-based package classification
- GPIO-controlled motor and diverter simulation
- Five-second delivery watchdog
- Jam detection and recovery
- Emergency stop and reset interlocks
- Production statistics
- Automated UART log validation

## System Architecture

```mermaid
flowchart TD
    A[Sensor Thread] --> B[Event Queue]
    B --> C[Controller Thread]
    C --> D[Watchdog Queue]
    D --> E[Watchdog Thread]
    E -->|Timeout event| B
    C --> F[GPIO Outputs]
    C --> G[UART Logs]
    G --> H[Python Tests]
```

## Controller State Machine

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> RUNNING : Package arrival
    RUNNING --> IDLE : Delivery confirmed
    RUNNING --> JAM : Delivery timeout
    RUNNING --> ESTOPPED : Emergency stop
    IDLE --> ESTOPPED : Emergency stop
    JAM --> RECOVERING : Obstruction cleared
    ESTOPPED --> RECOVERING : Button released
    RECOVERING --> IDLE : Manual reset
    RECOVERING --> ESTOPPED : Emergency stop
```

## Sorting Rules

| Weight | Classification | Destination |
|---|---|---|
| 1–499 g | Light | Lane A |
| 500–1499 g | Medium | Lane B |
| 1500 g and above | Heavy | Lane C |

## GPIO Mapping

| Pin | Function |
|---|---|
| PD12 | Conveyor motor |
| PD13 | Lane B diverter |
| PD14 | Fault indicator |
| PD15 | Lane C diverter |

## Simulation Results

| Metric | Result |
|---|---:|
| Packages introduced | 8 |
| Successful deliveries | 6 |
| Lane A deliveries | 2 |
| Lane B deliveries | 2 |
| Lane C deliveries | 2 |
| Jam events | 1 |
| Emergency stops | 1 |
| Premature resets rejected | 2 |
| Successful recoveries | 2 |

The simulation deliberately introduces a missing delivery event
and an emergency stop to verify fault handling.

## Build and Run

From the application directory in a configured Zephyr workspace,
with Renode installed in ~/renode_portable, execute:

```bash
bash verify.sh
```

## Automated Testing

The Python test suite checks classification, delivery events,
watchdog behaviour, emergency stops, reset protection, recovery,
GPIO commands, production statistics and final controller state.

```bash
python3 tests/test_sortline.py
```

## Limitations

This project uses simulated sensor inputs and emulated GPIO.
Physical hardware validation and industrial safety certification
are outside the scope of this implementation.

## Author

Ajay Ramana V P
