#ifndef SECURE_JOB_H
#define SECURE_JOB_H

#include <stdint.h>

/* PC frame: 'S' + 128 program bytes as hex + 64 raw ECDSA bytes as hex. */
void SecureJob_Init(void);
void SecureJob_OnByte(uint8_t byte);
void SecureJob_OnShrikeByte(uint8_t byte);
void SecureJob_Task(void);

#endif
