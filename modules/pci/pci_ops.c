#include <modules/pci/pci_ops.h>
#include <common/string.h>
#include <common/bit.h>
int next_bus_number;
int recursion_depth;
/*TODO: enable device*/
bool is_pci_bridge(pci_common_header_t *common)
{
        return common->class_code == 0x06;
}
bool pci_bridge_need_scan(pci_common_header_t *common)
{
        return common->class_code == 0x06
               && (common->subclass == 0x04 || common->subclass == 0x07);
}
void configure_pci_bridge_bus(u8 bus, u8 device, u8 func, u8 primary,
                              u8 secondary, u8 subordinate)
{
        pci_config_write_IO_dword(bus,
                                  device,
                                  func,
                                  0x18,
                                  ((subordinate << 16) | (secondary << 8)
                                   | (primary)));
}
struct pci_node *pci_scan_device(pci_scan_callback callback, u8 bus, u8 device,
                                 u8 func, pci_header_t *header,
                                 pci_common_header_t *common,
                                 struct pci_node *parent_pci_tree_node)
{
        (void)parent_pci_tree_node;
        u32 *ptr = (u32 *)common;
        struct pci_node *pci_device = NULL;
        error_t e = 0;
        for (int i = 0; i < 4; i++) {
                ptr[i] = pci_config_read_IO_dword(bus, device, 0, i * 4);
        }
        for (int i = 4; i < 16; i++) {
                ptr[i] = pci_config_read_IO_dword(bus, device, 0, i * 4);
        }
        if (pci_bridge_need_scan(common)) {
                u8 new_secondary = next_bus_number++;

                /*need to generate some data structure*/
                pci_device = callback(bus, device, func, header);
                if (!pci_device)
                        return pci_device;

                configure_pci_bridge_bus(
                        bus, device, func, bus, new_secondary, 0xFF);
                recursion_depth++;
                // u8 bus_before = next_bus_number;
                e = pci_scan_bus(callback, new_secondary, pci_device);
                recursion_depth--;
                u8 new_subordinate = next_bus_number - 1;

                configure_pci_bridge_bus(
                        bus, device, func, bus, new_secondary, new_subordinate);
                if (e)
                        return NULL;

                pci_tree_set_pci_bus_info(
                        pci_device, bus, new_secondary, new_subordinate);

        } else {
                pci_device = callback(bus, device, func, header);
        }
        return pci_device;
}
error_t pci_scan_bus(pci_scan_callback callback, u8 bus,
                     struct pci_node *parent_pci_tree_node)
{
        if (recursion_depth > PCI_MAX_RECURSION_DEPTH) {
                print("[ERROR] PCI recursion depth is tooo deep\n");
                return -1;
        }
        struct pci_node *pci_device = NULL;
        for (int device = 0; device < PCI_MAX_DEVICE; device++) {
                if (!pci_device_exists(bus, device, 0))
                        continue;
                pci_header_t header;
                pci_common_header_t *common = &header.common;

                pci_device = pci_scan_device(callback,
                                             bus,
                                             device,
                                             0,
                                             &header,
                                             common,
                                             parent_pci_tree_node);
                if (!pci_device)
                        continue;

                tree_node_insert(&parent_pci_tree_node->dev_node.node,
                                 &pci_device->dev_node.node);

                if (common->header_type & 0x80) {
                        for (int func = 1; func < PCI_MAX_FUNCTION; func++) {
                                if (pci_device_exists(bus, device, func)) {
                                        pci_device = pci_scan_device(
                                                callback,
                                                bus,
                                                device,
                                                func,
                                                &header,
                                                common,
                                                parent_pci_tree_node);
                                        if (!pci_device)
                                                continue;
                                        tree_node_insert(
                                                &parent_pci_tree_node->dev_node
                                                         .node,
                                                &pci_device->dev_node.node);
                                }
                        }
                }
        }
        return 0;
}
error_t pci_scan_all(pci_scan_callback callback, struct pci_node *root)
{
        next_bus_number = 1;
        recursion_depth = 0;
        /*we only scan the bus 0 and other bus will be scanned from bus 0*/
        pci_scan_bus(callback, 0, root);

        print("[    PCI start    ]\n");
        print_pci_tree(root, 1);
        print("[    PCI end    ]\n");
        return 0;
}
bool pci_bar_resource_assigned(struct pci_node *pci_dev, int bar_number)
{
        /*TODO:we directly reuse the bios assignment,
        but sometimes we need to assign it by ourself,
        we need to check the value of origin val*/
        (void)pci_dev;
        (void)bar_number;
        return true;
}
void pci_read_irq_from_header(struct pci_node *pci_dev, const pci_header_t *hdr)
{
        if (!pci_dev || !hdr)
                return;
        pci_dev->interrupt_pin = 0;
        pci_dev->interrupt_line = 0xff;
        u8 header_type = hdr->common.header_type & 0x7f;
        if (header_type == 0) {
                pci_dev->interrupt_pin = hdr->type0.interrupt_pin;
                pci_dev->interrupt_line = hdr->type0.interrupt_line;
        } else if (header_type == 1) {
                pci_dev->interrupt_pin = hdr->type1.interrupt_pin;
                pci_dev->interrupt_line = hdr->type1.interrupt_line;
        }
        if (pci_dev->interrupt_pin == 0)
                pci_dev->interrupt_line = 0xff;
}

u64 pci_assign_bar_resource(struct pci_node *pci_dev, int bar_number)
{
        /*TODO:we directly reuse the bios assignment,
        but sometimes we need to assign it by ourself*/
        (void)pci_dev;
        (void)bar_number;
        return 0;
}
error_t pci_scan_bar(struct pci_node *pci_dev, const pci_header_t *hdr)
{
        u64 bar_offset = 0;
        u64 last_bar_offset = 0;
        u8 header_type = hdr->common.header_type & 0x7f;

        if (header_type == 0) {
                bar_offset = (vaddr) & (hdr->type0.bar[0]) - (vaddr)hdr;
                last_bar_offset = (vaddr) & (hdr->type0.bar[5]) - (vaddr)hdr;
        } else if (header_type == 1) {
                bar_offset = (vaddr) & (hdr->type1.bar[0]) - (vaddr)hdr;
                last_bar_offset = (vaddr) & (hdr->type1.bar[1]) - (vaddr)hdr;
        }
        for (u64 offset = bar_offset; offset <= last_bar_offset; offset += 4) {
                int bar_number = (offset - bar_offset) / 4;
                u32 origin_val, probe_val;
                u32 size = 0;
                origin_val = pci_config_read_IO_dword(
                        pci_dev->bus, pci_dev->device, pci_dev->func, offset);

                if (!origin_val || origin_val == 0xffffffff)
                        continue;
                pci_dev->bar[bar_number].flags |= PCI_RESOURCE_EXIST;

                pci_config_write_IO_dword(pci_dev->bus,
                                          pci_dev->device,
                                          pci_dev->func,
                                          offset,
                                          PCI_BASE_ADDRESS_PROBE_MASK);
                probe_val = pci_config_read_IO_dword(
                        pci_dev->bus, pci_dev->device, pci_dev->func, offset);
                if (!pci_bar_resource_assigned(pci_dev, bar_number))
                        origin_val =
                                pci_assign_bar_resource(pci_dev, bar_number);
                pci_config_write_IO_dword(pci_dev->bus,
                                          pci_dev->device,
                                          pci_dev->func,
                                          offset,
                                          origin_val);

                if (probe_val & PCI_BASE_ADDRESS_SPACE_IO) {
                        pci_dev->bar[bar_number].flags |= PCI_RESOURCE_IO;
                        size = ~(probe_val & PCI_BASE_ADDRESS_IO_MASK) + 1;
                        region_set(&pci_dev->bar[bar_number].reg,
                                   origin_val,
                                   size);
                } else {
                        u64 bar_addr;
                        u64 bar_len;

                        pci_dev->bar[bar_number].flags |= PCI_RESOURCE_MEM;
                        if (probe_val & PCI_BASE_ADDRESS_MEM_TYPE_PREFETCH) {
                                pci_dev->bar[bar_number].flags |=
                                        PCI_RESOURCE_PREFETCH;
                        }
                        if ((probe_val & PCI_BASE_ADDRESS_MEM_TYPE_MASK)
                            == PCI_BASE_ADDRESS_MEM_TYPE_64) {
                                u32 origin_val_hi, probe_val_hi;

                                pci_dev->bar[bar_number].flags |=
                                        PCI_RESOURCE_MEM_64;
                                offset += 4;
                                if (offset > last_bar_offset) {
                                        pr_error(
                                                "[ERROR] PCI find a 64 BAR but out of range\n");
                                        return -1;
                                }
                                origin_val_hi = pci_config_read_IO_dword(
                                        pci_dev->bus,
                                        pci_dev->device,
                                        pci_dev->func,
                                        offset);
                                pci_config_write_IO_dword(
                                        pci_dev->bus,
                                        pci_dev->device,
                                        pci_dev->func,
                                        offset,
                                        PCI_BASE_ADDRESS_PROBE_MASK);
                                probe_val_hi = pci_config_read_IO_dword(
                                        pci_dev->bus,
                                        pci_dev->device,
                                        pci_dev->func,
                                        offset);
                                if (!pci_bar_resource_assigned(pci_dev,
                                                               bar_number))
                                        origin_val_hi = pci_assign_bar_resource(
                                                pci_dev, bar_number);
                                pci_config_write_IO_dword(pci_dev->bus,
                                                          pci_dev->device,
                                                          pci_dev->func,
                                                          offset,
                                                          origin_val_hi);
                                u64 probe64 = ((u64)probe_val_hi << 32)
                                          | (probe_val
                                             & PCI_BASE_ADDRESS_MEM_MASK);
                                bar_len = (~probe64) + 1;
                                bar_addr = ((u64)origin_val_hi << 32)
                                           | origin_val;
                        } else {
                                bar_len =
                                        ~(probe_val & PCI_BASE_ADDRESS_MEM_MASK)
                                        + 1;
                                bar_addr = origin_val;
                        }
                        region_set(&pci_dev->bar[bar_number].reg,
                                   bar_addr,
                                   bar_len);
                }
        }
		/*TODO:ROM dev,should not in upper for loop*/
        return 0;
}
static error_t pci_enable_command(struct pci_node *pci_device)
{
        u8 cmd_offset = offsetof(pci_common_header_t, command);
        u16 command = (u16)pci_config_read_IO_dword(pci_device->bus,
                                                    pci_device->device,
                                                    pci_device->func,
                                                    cmd_offset);
        command = set_mask_u16(command, PCI_COMMAND_IO);
        command = set_mask_u16(command, PCI_COMMAND_MEMORY);
        command = set_mask_u16(command, PCI_COMMAND_MASTER);
        pci_config_write_IO_dword(pci_device->bus,
                                  pci_device->device,
                                  pci_device->func,
                                  cmd_offset,
                                  command);
        return 0;
}
static error_t pci_disable_command(struct pci_node *pci_device)
{
        u8 cmd_offset = offsetof(pci_common_header_t, command);
        u16 command = (u16)pci_config_read_IO_dword(pci_device->bus,
                                                    pci_device->device,
                                                    pci_device->func,
                                                    cmd_offset);

        command = clear_mask_u16(command, PCI_COMMAND_IO);
        command = clear_mask_u16(command, PCI_COMMAND_MEMORY);
        command = clear_mask_u16(command, PCI_COMMAND_MASTER);
        pci_config_write_IO_dword(pci_device->bus,
                                  pci_device->device,
                                  pci_device->func,
                                  cmd_offset,
                                  command);
        return 0;
}
/*capabilities funcs*/

/*power part*/
error_t pci_power_up(struct pci_node *pci_device)
{
        (void)pci_device;
        return 0;
}

error_t pci_power_down(struct pci_node *pci_device)
{
        (void)pci_device;
        return 0;
}

error_t pci_enable_resources(struct pci_node *pci_device)
{
        error_t e = 0;
        if (!pci_device)
                return -1;
        if ((e = pci_power_up(pci_device)))
                return e;
        if ((e = pci_enable_command(pci_device))) {
                pci_power_down(pci_device);
                return e;
        }
        return 0;
}

error_t pci_disable_resources(struct pci_node *pci_device)
{
        if (!pci_device)
                return -1;
        pci_disable_command(pci_device);
        pci_power_down(pci_device);
        return 0;
}

/* @p dev->res already allocated by caller. */
static error_t pci_ops_fill(struct device_node *dev, u32 irq_index)
{
        struct pci_node *pci = device_to_pci(dev);
        struct dev_res *res;
        struct dev_irq *irq;
        int i;
        u32 n_mem = 0;

        (void)irq_index;
        if (!pci || !dev->res)
                return -1;

        res = dev->res;

        for (i = 0; i < MAX_PCI_BAR_NUMBER; i++) {
                paddr bar_phys;

                if (!(pci->bar[i].flags & PCI_RESOURCE_EXIST)
                    || !(pci->bar[i].flags & PCI_RESOURCE_MEM)
                    || !pci->bar[i].reg.len)
                        continue;

                if (pci->bar[i].flags & PCI_RESOURCE_MEM_64)
                        bar_phys = (paddr)(pci->bar[i].reg.addr & ~0xfull);
                else
                        bar_phys = (paddr)(pci->bar[i].reg.addr
                                           & (u64)PCI_BASE_ADDRESS_MEM_MASK);
                res->mmios[i].paddr = bar_phys;
                res->mmios[i].len = pci->bar[i].reg.len;
                res->mmios[i].vaddr = 0;
                n_mem++;
        }
        if (!n_mem)
                return -1;
        /* Sparse BAR slots: empty early BARs, later ones may exist. */
        res->n_mmio = MAX_PCI_BAR_NUMBER;

        irq = &res->irq;
        irq->hwirq = DEV_HWIRQ_INVALID;
        irq->trigger = IRQ_TRIGGER_LEVEL;
        irq->polarity = IRQ_POLARITY_ACTIVE_LOW;

        if (pci->interrupt_pin == 0 || pci->interrupt_line == 0xff)
                return 0;

        irq->hwirq = (hwirq_t)pci->interrupt_line;
        return 0;
}

static error_t pci_ops_enable_hw(struct device_node *dev)
{
        struct pci_node *pci = device_to_pci(dev);

        if (!pci)
                return -1;
        if (pci_enable_resources(pci) != 0)
                return -1;
        return 0;
}

static error_t pci_ops_disable_hw(struct device_node *dev)
{
        struct pci_node *pci = device_to_pci(dev);

        if (!pci)
                return -1;
        if (pci_disable_resources(pci) != 0)
                return -1;
        return 0;
}

static bool pci_ops_match(struct device_node *dev,
                          const struct device_match *target)
{
        if (!target || target->type != DEVICE_MATCH_PCI)
                return false;
        struct pci_node *pci = device_to_pci(dev);
        if (!pci)
                return false;
        return pci->vendor_id == target->vendor
               && pci->device_id == target->device;
}

const struct device_ops pci_device_ops = {
        .fill = pci_ops_fill,
        .enable_hw = pci_ops_enable_hw,
        .disable_hw = pci_ops_disable_hw,
        .match = pci_ops_match,
};
