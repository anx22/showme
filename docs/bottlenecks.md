# Why is my GPU not at 100% while rendering?

[Deutsch](bottlenecks.de.md)

Usually because it is waiting for something else. This guide shows how to find out what, using tools you already have.

## First check whether anything is wrong

A GPU that is not fully used is only a problem if you expect it to be. Loading a scene, building acceleration structures or writing frames keeps the CPU or the drive busy while the GPU idles. Look at the phase that takes the longest.

Also check that you are reading the right graph. Task Manager splits the GPU into engines, and rendering with CUDA or OptiX may not appear under **3D**. On the **Performance → GPU** tab, use the small arrow above a graph to switch it to another engine.

## One CPU core at its limit

**Pattern:** GPU load is low, total CPU load looks harmless, one core is at 100%.

On a CPU with 16 threads, a single thread running flat out raises the total by only about 6%. In Task Manager, right-click the CPU graph and choose **Change graph to → Logical processors**. Windows may move the thread between cores, so also look for a busy core that jumps around.

**What helps:** higher single-core speed, fewer scene elements that are evaluated on one thread, caching simulations and generators.

## VRAM is full

**Pattern:** dedicated GPU memory is close to its capacity, shared GPU memory or PCIe traffic rises, GPU load drops.

Full VRAM alone proves nothing, because many programs reserve what they can get. What matters is whether data starts moving back and forth. Some renderers handle this well for certain data: according to [Maxon](https://support.maxon.net/hc/en-us/articles/1500006456741-What-is-out-of-core-rendering), Redshift can keep large texture sets in system memory without a loss of speed, while other data costs performance or can abort the render. Task Manager shows dedicated and shared GPU memory; GPU-Z shows the bus interface load.

**What helps:** closing other programs that use the GPU, smaller textures, instances instead of copies, lower subdivision.

## The GPU is throttling

**Pattern:** load stays high, the clock falls, frames take longer.

Load only says that the GPU is busy, not how fast it is working. With an NVIDIA card, run this while rendering:

```
nvidia-smi -q -d PERFORMANCE
```

The output lists the active reasons for a reduced clock. NVIDIA [distinguishes](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlClocksEventReasons.html) between a power cap and thermal slowdown, among others. A power cap under full load is common and not a fault. Thermal slowdown points to cooling.

## The drive can't keep up

**Pattern:** the drive is active 100% of the time, but moves little data and responds slowly.

Active time alone is misleading. A fast SSD can be active 100% of the time and still have headroom. In Task Manager, compare **Active time** with the transfer rate and **Average response time**.

**What helps:** keeping caches and media on a separate drive, leaving free space on SSDs, fewer very small files.

## Order matters

Several of these patterns often appear together. The cause is usually the one that changed first. That is the idea behind Show Me: all resources share one time axis.
