#include <modules/pci/dev_tree.h>
#include <modules/log/log.h>
#include <rendezvos/device/device.h>

void print_pci_tree(struct pci_node *pci_parent_node, int level)
{
        struct tree_node *parent_t_node = &pci_parent_node->dev_node.node;
        for_each_tree_node_child(parent_t_node)
        {
                struct pci_node *pci_device =
                        container_of(t_node, struct pci_node, dev_node.node);
                for (int i = 0; i < level; i++)
                        print("  ");
                print("Found PCI device at %lx:%lx.%lx\n",
                      pci_device->bus,
                      pci_device->device,
                      pci_device->func);
                for (int i = 0; i < level; i++)
                        print("  ");
                print("  Vendor: %lx, Device: %lx\n",
                      pci_device->vendor_id,
                      pci_device->device_id);
                for (int i = 0; i < level; i++)
                        print("  ");
                print("  Class: %lx, Subclass: %lx, ProgIF: %lx\n",
                      pci_device->class_code,
                      pci_device->subclass,
                      pci_device->prog_if);

                for (int i = 0; i < MAX_PCI_BAR_NUMBER; i++) {
                        if (pci_device->bar[i].flags & PCI_RESOURCE_EXIST) {
                                for (int j = 0; j < level; j++)
                                        print("  ");
                                print("  BAR%d start: 0x%lx, len: 0x%lx, flags:0x%lx\n",
                                      i,
                                      pci_device->bar[i].reg.addr,
                                      pci_device->bar[i].reg.len,
                                      pci_device->bar[i].flags);
                        }
                }
                print_pci_tree(pci_device, level + 1);
        }
}
struct pci_node *pci_get_device_dfs(u16 vendor_id, u16 device_id,
                                    struct pci_node *start_node)
{
        if (vendor_id == start_node->vendor_id
            && device_id == start_node->device_id) {
                return start_node;
        }
        struct tree_node *parent_t_node = &start_node->dev_node.node;
        for_each_tree_node_child(parent_t_node)
        {
                struct pci_node *res = pci_get_device_dfs(
                        vendor_id,
                        device_id,
                        container_of(t_node, struct pci_node, dev_node.node));
                if (res)
                        return res;
        }
        return NULL;
}
struct pci_node *pci_get_device(u16 vendor_id, u16 device_id,
                                struct pci_node *start_node)
{
        if (!start_node)
                start_node = device_to_pci(dev_root);
        if (!start_node)
                return NULL;
        struct pci_node *res =
                pci_get_device_dfs(vendor_id, device_id, start_node);
        if (res)
                res->ref_count += 1;
        return res;
}
void pci_put_device(struct pci_node *pci_device)
{
        pci_device->ref_count -= 1;
        if (pci_device->ref_count < 0)
                pci_device->ref_count = 0;
}
