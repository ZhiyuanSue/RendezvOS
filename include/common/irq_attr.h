#ifndef _RENDEZVOS_IRQ_ATTR_H_
#define _RENDEZVOS_IRQ_ATTR_H_

enum irq_trigger {
        IRQ_TRIGGER_EDGE = 0,
        IRQ_TRIGGER_LEVEL = 1,
};

enum irq_polarity {
        IRQ_POLARITY_ACTIVE_HIGH = 0,
        IRQ_POLARITY_ACTIVE_LOW = 1,
};

#endif /* _RENDEZVOS_IRQ_ATTR_H_ */
