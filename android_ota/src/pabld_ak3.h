#ifndef PABL_PABLD_AK3_H
#define PABL_PABLD_AK3_H

#ifdef __cplusplus
extern "C" {
#endif

/* AnyKernel3 compatible flasher for the PABL-FB trailing boot layout. */
int pabld_cmd_ak3_probe(int argc, char **argv);
int pabld_cmd_ak3_dump_boot(int argc, char **argv);
int pabld_cmd_ak3_flash_boot(int argc, char **argv);
int pabld_cmd_flash_ak3(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* PABL_PABLD_AK3_H */
