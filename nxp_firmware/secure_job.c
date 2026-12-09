#include "secure_job.h"

#include <string.h>
#include "usb_host_config.h"
#include "usb_host.h"
#include "usb_host_cdc.h"
#include "host_cdc.h"
#include "fsl_debug_console.h"
#include "developer_public_key.h"
#include <mcuxClEls.h>
#include <mcuxCsslFlowProtection.h>
#include <mcuxClCore_FunctionIdentifiers.h>
#include <mcuxClExample_ELS_Helper.h>

#define PROGRAM_SIZE 128U
#define SIGNATURE_SIZE 64U
#define FRAME_HEX_SIZE ((PROGRAM_SIZE + SIGNATURE_SIZE) * 2U)

extern usb_uart_buffer_struct_t *g_EmptyQueue;
extern usb_uart_buffer_struct_t *g_UsbSendQueue;
extern usb_uart_buffer_struct_t *g_UartSendQueue;
extern volatile uint8_t g_UartSendBusy;
extern volatile uint8_t g_AttachFlag;
extern usb_uart_buffer_struct_t *getNodeFromQueue(usb_uart_buffer_struct_t **queue);
extern void insertNodeToQueue(usb_uart_buffer_struct_t **queue, usb_uart_buffer_struct_t *node);

static uint8_t s_program[PROGRAM_SIZE];
static uint8_t s_signature[SIGNATURE_SIZE];
static uint8_t s_hex[FRAME_HEX_SIZE];
static uint8_t s_send[1U + PROGRAM_SIZE * 2U];
static uint8_t s_hash_input[192U] __attribute__((aligned(4)));
static uint32_t s_digest[8U];
static uint32_t s_signature_and_key[32U];
static uint32_t s_recalculated_r[8U];
static uint32_t s_event_public_key[16U];
static uint32_t s_event_signature[16U];
static uint32_t s_event_digest[8U];
static uint8_t s_event_input[64U] __attribute__((aligned(4)));
static volatile uint8_t s_result_ready;
static volatile uint8_t s_result_char;
static uint8_t s_result_match;
static uint8_t s_waiting_result;
static uint8_t s_event_key_ready;
static volatile uint16_t s_hex_count;
static volatile uint8_t s_ready;
static volatile uint8_t s_bad_frame;
static uint16_t s_send_offset;
static uint8_t s_forwarding;
static uint8_t s_els_ready;

static int HexValue(uint8_t c)
{
    if ((c >= '0') && (c <= '9')) return (int)(c - '0');
    if ((c >= 'A') && (c <= 'F')) return (int)(c - 'A' + 10);
    if ((c >= 'a') && (c <= 'f')) return (int)(c - 'a' + 10);
    return -1;
}

void SecureJob_Init(void)
{
    s_els_ready = mcuxClExample_Els_Init(MCUXCLELS_RESET_DO_NOT_CANCEL) ? 1U : 0U;
    usb_echo(s_els_ready ? "SECURE_READY\r\n" : "ELS_INIT_FAILED\r\n");
    if (s_els_ready)
    {
        mcuxClEls_EccKeyGenOption_t options = {0U};
        options.bits.kgsrc = MCUXCLELS_ECC_OUTPUTKEY_RANDOM;
        options.bits.kgsign = MCUXCLELS_ECC_PUBLICKEY_SIGN_DISABLE;
        options.bits.kgsign_rnd = MCUXCLELS_ECC_NO_RANDOM_DATA;
        mcuxClEls_KeyProp_t properties = {0U};
        properties.bits.upprot_priv = MCUXCLELS_KEYPROPERTY_PRIVILEGED_FALSE;
        properties.bits.upprot_sec = MCUXCLELS_KEYPROPERTY_SECURE_TRUE;
        MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(key_result, key_token,
            mcuxClEls_EccKeyGen_Async(options, 0U, 10U, properties, NULL,
                                      (uint8_t *)s_event_public_key));
        if ((key_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_EccKeyGen_Async)) ||
            (key_result != MCUXCLELS_STATUS_OK_WAIT))
        {
            usb_echo("EVENT_KEY_ERROR\r\n");
            return;
        }
        MCUX_CSSL_FP_FUNCTION_CALL_END();
        MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(wait_result, wait_token,
            mcuxClEls_WaitForOperation(MCUXCLELS_ERROR_FLAGS_CLEAR));
        s_event_key_ready = (wait_token == MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_WaitForOperation)) &&
                            (wait_result == MCUXCLELS_STATUS_OK);
        MCUX_CSSL_FP_FUNCTION_CALL_END();
        usb_echo(s_event_key_ready ? "EVENT_KEY_READY\r\n" : "EVENT_KEY_ERROR\r\n");
    }
}

void SecureJob_OnShrikeByte(uint8_t byte)
{
    static const char marker[] = "RESULT=";
    if (!s_waiting_result || s_result_ready) return;
    if (s_result_match == sizeof(marker) - 1U)
    {
        s_result_match = 0U;
        if ((byte >= '0') && (byte <= '3'))
        {
            s_result_char = byte;
            s_result_ready = 1U;
        }
        return;
    }
    if (byte == (uint8_t)marker[s_result_match]) s_result_match++;
    else s_result_match = (byte == 'R') ? 1U : 0U;
}

static void EmitHex(const char *label, const uint8_t *data, size_t size)
{
    static const char digits[] = "0123456789ABCDEF";
    char line[96];
    size_t pos = 0U;
    while (*label != '\0') line[pos++] = *label++;
    for (size_t i = 0U; i < size; i++)
    {
        line[pos++] = digits[data[i] >> 4U];
        line[pos++] = digits[data[i] & 15U];
    }
    line[pos++] = '\r';
    line[pos++] = '\n';
    line[pos] = '\0';
    usb_echo(line);
}

static void EmitSignedEvent(void)
{
    if (!s_event_key_ready)
    {
        usb_echo("EVENT_SIGN_ERROR\r\n");
        return;
    }
    memset(s_event_input, 0, sizeof(s_event_input));
    memcpy(s_event_input, s_digest, 32U);
    s_event_input[32U] = s_result_char;
    s_event_input[33U] = 0x80U;
    s_event_input[62U] = 0x01U;
    s_event_input[63U] = 0x08U; /* (32 + 1) * 8 bits */
    mcuxClEls_HashOption_t hash_options = {0U};
    hash_options.bits.hashini = MCUXCLELS_HASH_INIT_ENABLE;
    hash_options.bits.hashoe = MCUXCLELS_HASH_OUTPUT_ENABLE;
    hash_options.bits.hashmd = MCUXCLELS_HASH_MODE_SHA_256;
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(hash_result, hash_token,
        mcuxClEls_Hash_Async(hash_options, s_event_input, sizeof(s_event_input),
                             (uint8_t *)s_event_digest));
    if ((hash_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_Hash_Async)) ||
        (hash_result != MCUXCLELS_STATUS_OK_WAIT)) goto error;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(wait_hash_result, wait_hash_token,
        mcuxClEls_WaitForOperation(MCUXCLELS_ERROR_FLAGS_CLEAR));
    if ((wait_hash_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_WaitForOperation)) ||
        (wait_hash_result != MCUXCLELS_STATUS_OK)) goto error;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    mcuxClEls_EccSignOption_t sign_options = {0U};
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(sign_result, sign_token,
        mcuxClEls_EccSign_Async(sign_options, 10U, (const uint8_t *)s_event_digest,
                                NULL, 0U, (uint8_t *)s_event_signature));
    if ((sign_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_EccSign_Async)) ||
        (sign_result != MCUXCLELS_STATUS_OK_WAIT)) goto error;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(wait_sign_result, wait_sign_token,
        mcuxClEls_WaitForOperation(MCUXCLELS_ERROR_FLAGS_CLEAR));
    if ((wait_sign_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_WaitForOperation)) ||
        (wait_sign_result != MCUXCLELS_STATUS_OK)) goto error;
    MCUX_CSSL_FP_FUNCTION_CALL_END();

    EmitHex("EVENT_HASH=", (const uint8_t *)s_digest, 32U);
    char result_line[] = "EVENT_RESULT=0\r\n";
    result_line[13] = (char)s_result_char;
    usb_echo(result_line);
    EmitHex("EVENT_PUB_X=", (const uint8_t *)s_event_public_key, 32U);
    EmitHex("EVENT_PUB_Y=", (const uint8_t *)s_event_public_key + 32U, 32U);
    EmitHex("EVENT_SIG_R=", (const uint8_t *)s_event_signature, 32U);
    EmitHex("EVENT_SIG_S=", (const uint8_t *)s_event_signature + 32U, 32U);
    return;
error:
    usb_echo("EVENT_SIGN_ERROR\r\n");
}

void SecureJob_OnByte(uint8_t byte)
{
    if (s_ready || s_forwarding || s_waiting_result) return;
    if (s_hex_count == 0U)
    {
        if (byte == 'S') s_hex_count = 1U;
        return;
    }
    if (HexValue(byte) < 0)
    {
        s_hex_count = 0U;
        s_bad_frame = 1U;
        return;
    }
    s_hex[s_hex_count - 1U] = byte;
    s_hex_count++;
    if (s_hex_count == FRAME_HEX_SIZE + 1U)
    {
        s_hex_count = 0U;
        s_ready = 1U;
    }
}

static uint8_t DecodeFrame(void)
{
    for (size_t i = 0U; i < PROGRAM_SIZE; i++)
    {
        int hi = HexValue(s_hex[i * 2U]);
        int lo = HexValue(s_hex[i * 2U + 1U]);
        if ((hi < 0) || (lo < 0)) return 0U;
        s_program[i] = (uint8_t)((hi << 4) | lo);
    }
    for (size_t i = 0U; i < SIGNATURE_SIZE; i++)
    {
        size_t j = (PROGRAM_SIZE + i) * 2U;
        int hi = HexValue(s_hex[j]);
        int lo = HexValue(s_hex[j + 1U]);
        if ((hi < 0) || (lo < 0)) return 0U;
        s_signature[i] = (uint8_t)((hi << 4) | lo);
    }
    return 1U;
}

static uint8_t VerifyWithEls(void)
{
    if (!s_els_ready) return 0U;
    /* SHA-256 padding: the 128-byte image becomes three 64-byte blocks. */
    memset(s_hash_input, 0, sizeof(s_hash_input));
    memcpy(s_hash_input, s_program, PROGRAM_SIZE);
    s_hash_input[PROGRAM_SIZE] = 0x80U;
    s_hash_input[190U] = 0x04U; /* 128 * 8 = 1024 bits */

    mcuxClEls_HashOption_t hash_options = {0U};
    hash_options.bits.hashini = MCUXCLELS_HASH_INIT_ENABLE;
    hash_options.bits.hashoe = MCUXCLELS_HASH_OUTPUT_ENABLE;
    hash_options.bits.hashmd = MCUXCLELS_HASH_MODE_SHA_256;
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(hash_result, hash_token,
        mcuxClEls_Hash_Async(hash_options, s_hash_input, sizeof(s_hash_input), (uint8_t *)s_digest));
    if ((hash_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_Hash_Async)) ||
        (hash_result != MCUXCLELS_STATUS_OK_WAIT)) return 0U;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(wait_hash_result, wait_hash_token,
        mcuxClEls_WaitForOperation(MCUXCLELS_ERROR_FLAGS_CLEAR));
    if ((wait_hash_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_WaitForOperation)) ||
        (wait_hash_result != MCUXCLELS_STATUS_OK)) return 0U;
    MCUX_CSSL_FP_FUNCTION_CALL_END();

    memcpy((uint8_t *)s_signature_and_key, s_signature, SIGNATURE_SIZE);
    memcpy((uint8_t *)s_signature_and_key + SIGNATURE_SIZE, developer_public_key, 64U);
    mcuxClEls_EccVerifyOption_t verify_options = {0U};
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(verify_result, verify_token,
        mcuxClEls_EccVerify_Async(verify_options, (const uint8_t *)s_digest,
                                  NULL, 0U, (const uint8_t *)s_signature_and_key,
                                  (uint8_t *)s_recalculated_r));
    if ((verify_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_EccVerify_Async)) ||
        (verify_result != MCUXCLELS_STATUS_OK_WAIT)) return 0U;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(wait_verify_result, wait_verify_token,
        mcuxClEls_WaitForOperation(MCUXCLELS_ERROR_FLAGS_CLEAR));
    if ((wait_verify_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_WaitForOperation)) ||
        (wait_verify_result != MCUXCLELS_STATUS_OK)) return 0U;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    mcuxClEls_HwState_t state;
    MCUX_CSSL_FP_FUNCTION_CALL_BEGIN(state_result, state_token, mcuxClEls_GetHwState(&state));
    if ((state_token != MCUX_CSSL_FP_FUNCTION_CALLED(mcuxClEls_GetHwState)) ||
        (state_result != MCUXCLELS_STATUS_OK)) return 0U;
    MCUX_CSSL_FP_FUNCTION_CALL_END();
    return (state.bits.ecdsavfy == MCUXCLELS_STATUS_ECDSAVFY_OK) &&
           (memcmp(s_recalculated_r, s_signature_and_key, 32U) == 0);
}

void SecureJob_Task(void)
{
    if (s_bad_frame)
    {
        s_bad_frame = 0U;
        usb_echo("BAD_FRAME\r\n");
    }
    if (s_ready)
    {
        uint8_t valid = DecodeFrame() && VerifyWithEls();
        s_ready = 0U;
        if (!valid)
        {
            usb_echo("AUTH_REJECT\r\n");
            return;
        }
        static const char hex[] = "0123456789ABCDEF";
        s_send[0] = 'L';
        for (size_t i = 0U; i < PROGRAM_SIZE; i++)
        {
            s_send[1U + i * 2U] = (uint8_t)hex[s_program[i] >> 4U];
            s_send[2U + i * 2U] = (uint8_t)hex[s_program[i] & 15U];
        }
        s_send_offset = 0U;
        s_forwarding = 1U;
        s_waiting_result = 1U;
        s_result_match = 0U;
        s_result_ready = 0U;
        usb_echo("AUTH_OK\r\n");
    }
    if (s_forwarding && g_AttachFlag)
    {
        usb_uart_buffer_struct_t *node = getNodeFromQueue(&g_EmptyQueue);
        if (node != NULL)
        {
            size_t remaining = sizeof(s_send) - s_send_offset;
            size_t count = remaining < USB_HOST_SEND_RECV_PER_TIME ? remaining : USB_HOST_SEND_RECV_PER_TIME;
            memcpy(node->buffer, s_send + s_send_offset, count);
            node->dataLength = (uint32_t)count;
            insertNodeToQueue(&g_UsbSendQueue, node);
            s_send_offset += (uint16_t)count;
            if (s_send_offset == sizeof(s_send)) s_forwarding = 0U;
        }
    }
    if (s_result_ready && !g_UartSendBusy && (g_UartSendQueue == NULL))
    {
        s_result_ready = 0U;
        s_waiting_result = 0U;
        EmitSignedEvent();
    }
}
