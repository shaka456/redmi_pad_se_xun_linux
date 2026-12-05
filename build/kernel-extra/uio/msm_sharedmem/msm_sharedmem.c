// SPDX-License-Identifier: GPL-2.0-only
/* Minimal mainline-compatible Qualcomm shared-memory UIO transport. */
#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/uio_driver.h>
#include <soc/qcom/secure_buffer.h>

#define DRIVER_NAME "msm_sharedmem"

struct msm_sharedmem {
	struct uio_info info;
	struct device *dev;
	void *cpu_addr;
	dma_addr_t dma_addr;
	size_t size;
	bool guarded;
};

static int msm_sharedmem_mmap_prepare(struct uio_info *info,
					      struct vm_area_desc *desc)
{
	struct msm_sharedmem *mem = info->priv;
	size_t len = desc->end - desc->start;

	if (desc->pgoff || len > mem->size)
		return -EINVAL;
	desc->page_prot = pgprot_writecombine(desc->page_prot);
	mmap_action_remap_full(desc, mem->dma_addr >> PAGE_SHIFT);
	return 0;
}

static int msm_sharedmem_probe(struct platform_device *pdev)
{
	struct msm_sharedmem *mem;
	struct resource *res;
	u32 client_id;
	size_t requested, total;
	int ret;

	if (of_property_read_u32(pdev->dev.of_node, "qcom,client-id",
					&client_id))
		return -EINVAL;
	if (client_id != 1)
		return -EINVAL;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res || !resource_size(res))
		return -EINVAL;
	requested = resource_size(res);
	mem = devm_kzalloc(&pdev->dev, sizeof(*mem), GFP_KERNEL);
	if (!mem)
		return -ENOMEM;

	mem->dev = &pdev->dev;
	mem->size = requested;
	mem->guarded = of_property_read_bool(pdev->dev.of_node,
					     "qcom,guard-memory");
	total = requested + (mem->guarded ? 2 * SZ_4K : 0);
	mem->cpu_addr = dma_alloc_coherent(&pdev->dev, total,
					   &mem->dma_addr, GFP_KERNEL);
	if (!mem->cpu_addr)
		return -ENOMEM;
	if (mem->guarded) {
		mem->cpu_addr = (char *)mem->cpu_addr + SZ_4K;
		mem->dma_addr += SZ_4K;
	}
	{
		u32 source[] = { VMID_HLOS };
		int dest_vmids[3] = { VMID_HLOS, VMID_MSS_MSA, VMID_NAV };
		int dest_perms[3] = { PERM_READ | PERM_WRITE,
					      PERM_READ | PERM_WRITE,
					      PERM_READ | PERM_WRITE };
		int dest_count = of_property_read_bool(pdev->dev.of_node,
							       "qcom,vm-nav-path") ? 3 : 2;
		ret = hyp_assign_phys(mem->dma_addr, mem->size, source, 1,
					      dest_vmids, dest_perms, dest_count);
	}
	if (ret) {
		dev_err(&pdev->dev, "SCM shared memory assignment failed: %d\n", ret);
		goto free_dma;
	}

	mem->info.name = "qcom_rmtfs_uio1";
	mem->info.version = "1.0";
	mem->info.mem[0].addr = mem->dma_addr;
	mem->info.mem[0].size = requested;
	mem->info.mem[0].memtype = UIO_MEM_PHYS;
	mem->info.mmap_prepare = msm_sharedmem_mmap_prepare;
	mem->info.priv = mem;
	ret = uio_register_device(&pdev->dev, &mem->info);
	if (ret) {
		if (mem->guarded) {
			mem->dma_addr -= SZ_4K;
			mem->cpu_addr = (char *)mem->cpu_addr - SZ_4K;
		}
		dma_free_coherent(&pdev->dev, total, mem->cpu_addr,
					  mem->dma_addr);
		return ret;
	}
	platform_set_drvdata(pdev, mem);
	dev_info(&pdev->dev, "sharedmem UIO client %u size %zu\n",
		 client_id, requested);
	return 0;

free_dma:
	if (mem->guarded) {
		mem->dma_addr -= SZ_4K;
		mem->cpu_addr = (char *)mem->cpu_addr - SZ_4K;
	}
	dma_free_coherent(&pdev->dev, total, mem->cpu_addr, mem->dma_addr);
	return ret;
}

static void msm_sharedmem_remove(struct platform_device *pdev)
{
	struct msm_sharedmem *mem = platform_get_drvdata(pdev);
	size_t total = mem->size + (mem->guarded ? 2 * SZ_4K : 0);
	void *cpu = mem->cpu_addr;
	dma_addr_t dma = mem->dma_addr;

	uio_unregister_device(&mem->info);
	if (mem->guarded) {
		cpu = (char *)cpu - SZ_4K;
		dma -= SZ_4K;
	}
	dma_free_coherent(&pdev->dev, total, cpu, dma);
}

static const struct of_device_id msm_sharedmem_of_match[] = {
	{ .compatible = "qcom,sharedmem-uio" },
	{ }
};
MODULE_DEVICE_TABLE(of, msm_sharedmem_of_match);

static struct platform_driver msm_sharedmem_driver = {
	.probe = msm_sharedmem_probe,
	.remove = msm_sharedmem_remove,
	.driver = {
		.name = DRIVER_NAME,
		.of_match_table = msm_sharedmem_of_match,
	},
};
module_platform_driver(msm_sharedmem_driver);
MODULE_LICENSE("GPL");
