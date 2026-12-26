module system_top (
    input  wire        CLK100MHZ,
    input  wire        CPU_RESETN,
    input  wire        PS2_CLK,
    input  wire        PS2_DATA,
    input  wire        UART_TXD_IN,
    output wire        UART_RXD_OUT,
    output wire        UART_CTS,

    // Onboard 16 MiB QSPI Flash, used in single-SPI mode.
    inout  wire [3:0]  QSPI_DQ,
    output wire        QSPI_CSN,

    output wire [3:0]  VGA_R,
    output wire [3:0]  VGA_G,
    output wire [3:0]  VGA_B,
    output wire        VGA_HS,
    output wire        VGA_VS,

    output wire        AUD_PWM,
    output wire        AUD_SD,

    // Nexys A7-100T onboard 128 MiB DDR2 SDRAM.
    output wire [12:0] ddr2_addr,
    output wire [2:0]  ddr2_ba,
    output wire        ddr2_ras_n,
    output wire        ddr2_cas_n,
    output wire        ddr2_we_n,
    output wire [0:0]  ddr2_ck_p,
    output wire [0:0]  ddr2_ck_n,
    output wire [0:0]  ddr2_cke,
    output wire [0:0]  ddr2_cs_n,
    output wire [1:0]  ddr2_dm,
    output wire [0:0]  ddr2_odt,
    inout  wire [15:0] ddr2_dq,
    inout  wire [1:0]  ddr2_dqs_p,
    inout  wire [1:0]  ddr2_dqs_n
);

    // clk_wiz VCO = 650 MHz: CLKOUT0 supports the fractional divide
    // required for 200 MHz, while CLKOUT1/2 provide exact 65/50 MHz.
    wire cpu_clk;
    wire vga_clk;
    wire ddr_clk;
    wire vga_locked;

    clk_wiz_0 u_clk_wiz (
        .clk_in1  (CLK100MHZ),
        .reset    (~CPU_RESETN),
        .locked   (vga_locked),
        .clk_out1 (ddr_clk),
        .clk_out2 (vga_clk),
        .clk_out3 (cpu_clk)
    );

    wire sys_rst_n = CPU_RESETN & vga_locked;
    wire reset     = ~sys_rst_n;
    wire uart_cpuhalt;
    wire uart_cpureset;
    wire cpu_reset = reset | uart_cpuhalt | uart_cpureset;

    // CPU instruction memory interface.
    wire [31:0] imemaddr;
    wire [31:0] imemdataout;
    wire        imemready;
    wire        imemclk;
    wire [31:0] bram_imemdataout;
    wire [31:0] ddr_imemdataout;
    wire        ddr_imemready;

    // CPU data memory interface.
    wire [31:0] dmemaddr;
    wire [31:0] dmemdataout;
    wire [31:0] dmemdatain;
    wire        dmemrdclk;
    wire        dmemwrclk;
    wire [2:0]  dmemop;
    wire        dmemwe;
    wire        dmemvalid;
    wire        dmemready;
    wire [31:0] dbgdata;

    rv32ip u_cpu (
        .clock        (cpu_clk),
        .reset        (cpu_reset),
        .imemaddr     (imemaddr),
        .imemdataout  (imemdataout),
        .imemready    (imemready),
        .imemclk      (imemclk),
        .dmemaddr     (dmemaddr),
        .dmemdataout  (dmemdataout),
        .dmemdatain   (dmemdatain),
        .dmemrdclk    (dmemrdclk),
        .dmemwrclk    (dmemwrclk),
        .dmemop       (dmemop),
        .dmemwe       (dmemwe),
        .dmemvalid    (dmemvalid),
        .dmemready    (dmemready),
        .dbgdata      (dbgdata)
    );

    // UART debugger: i = load instruction HEX, d = load data HEX,
    // q = finish and restart, r = reset CPU. Responses are uppercase ACKs.
    wire [31:0] uart_instaddr;
    wire [31:0] uart_instdata;
    wire        uart_iwe;
    wire [31:0] uart_dataaddr;
    wire [31:0] uart_mdata;
    wire        uart_dwe;
    wire [7:0]  uart_stream_data;
    wire [8:0]  uart_stream_count;
    wire        uart_stream_overflow;
    reg         uart_stream_enable;
    wire        uart_stream_pop;
    wire        uart_stream_autostart;
    wire        uart_stream_tx_write = mem_write && uart_stream_sel &&
                                      (mem_addr[3:0] == 4'hc) &&
                                      (mem_wstrb == 4'b1111);
    wire        uart_stream_tx_ready;

    uart_debug u_uart_debug (
        .clk       (cpu_clk),
        .rst_n     (sys_rst_n),
        .txd_in    (UART_TXD_IN),
        .rxd_out   (UART_RXD_OUT),
        .instaddr  (uart_instaddr),
        .instdata  (uart_instdata),
        .iwe       (uart_iwe),
        .dataaddr  (uart_dataaddr),
        .mdata     (uart_mdata),
        .dwe       (uart_dwe),
        .cpuhalt   (uart_cpuhalt),
        .cpureset  (uart_cpureset),
        .stream_enable   (uart_stream_enable),
        .stream_pop      (uart_stream_pop),
        .stream_data     (uart_stream_data),
        .stream_count    (uart_stream_count),
        .stream_overflow (uart_stream_overflow),
        .stream_autostart (uart_stream_autostart),
        .stream_tx_write (uart_stream_tx_write),
        .stream_tx_data  (mem_wdata[7:0]),
        .stream_tx_ready (uart_stream_tx_ready)
    );

    // Hardware flow control is unused; CTS is permanently asserted low.
    assign UART_CTS = 1'b0;

    // Port A is written by UART; port B keeps the original CPU read timing.
    imem u_imem (
        .clka  (cpu_clk),
        .wea   (uart_iwe),
        .addra (uart_instaddr[17:2]),
        .dina  (uart_instdata),
        .clkb  (imemclk),
        .enb   (1'b1),
        .addrb (imemaddr[17:2]),
        .doutb (bram_imemdataout)
    );

    // BRAM remains the bootloader/terminal instruction store.  DDR execution
    // uses a separate read-only I-Cache and never changes the UART loader.
    wire imem_ddr_sel = (imemaddr[31:27] == 5'b00010);
    assign imemdataout = imem_ddr_sel ? ddr_imemdataout : bram_imemdataout;
    assign imemready = imem_ddr_sel ? (ddr_calib_cpu && ddr_imemready) : 1'b1;

    // One AXI4-Lite data path.  The UART debug write ports remain unchanged,
    // so the original loader can still recover the CPU.
    wire bus_rst_n = ~cpu_reset;

    // Two mutually exclusive data paths share the CPU data port.
    // DDR2: 0x10000000-0x17FFFFFF; all other addresses retain the MMIO map.
    wire ddr_sel = (dmemaddr[31:27] == 5'b00010);
    wire mmio_req_ready;
    wire [31:0] mmio_req_rdata;
    wire ddr_req_ready;
    wire [31:0] ddr_req_rdata;
    wire ddr_calib_cpu;
    wire [31:0] ddr_debug_status;
    wire [31:0] ddr_cache_status;
    wire [31:0] ddr_icache_status;
    wire [31:0] dma_read_data;

    assign dmemready   = ddr_sel ? ddr_req_ready : mmio_req_ready;
    assign dmemdataout = ddr_sel ? ddr_req_rdata : mmio_req_rdata;

    wire [31:0] m_axi_awaddr;
    wire [2:0]  m_axi_awprot;
    wire [2:0]  m_axi_awsize;
    wire        m_axi_awvalid;
    wire        m_axi_awready;
    wire [31:0] m_axi_wdata;
    wire [3:0]  m_axi_wstrb;
    wire        m_axi_wvalid;
    wire        m_axi_wready;
    wire [1:0]  m_axi_bresp;
    wire        m_axi_bvalid;
    wire        m_axi_bready;
    wire [31:0] m_axi_araddr;
    wire [2:0]  m_axi_arprot;
    wire [2:0]  m_axi_arsize;
    wire        m_axi_arvalid;
    wire        m_axi_arready;
    wire [31:0] m_axi_rdata;
    wire [1:0]  m_axi_rresp;
    wire        m_axi_rvalid;
    wire        m_axi_rready;

    axi4_lite_master u_axi_master (
        .clk           (cpu_clk),
        .rst_n         (bus_rst_n),
        .req           (dmemvalid && !ddr_sel),
        .req_write     (dmemwe),
        .req_addr      (dmemaddr),
        .req_wdata     (dmemdatain),
        .req_op        (dmemop),
        .req_ready     (mmio_req_ready),
        .req_rdata     (mmio_req_rdata),
        .m_axi_awaddr  (m_axi_awaddr),
        .m_axi_awprot  (m_axi_awprot),
        .m_axi_awsize  (m_axi_awsize),
        .m_axi_awvalid (m_axi_awvalid),
        .m_axi_awready (m_axi_awready),
        .m_axi_wdata   (m_axi_wdata),
        .m_axi_wstrb   (m_axi_wstrb),
        .m_axi_wvalid  (m_axi_wvalid),
        .m_axi_wready  (m_axi_wready),
        .m_axi_bresp   (m_axi_bresp),
        .m_axi_bvalid  (m_axi_bvalid),
        .m_axi_bready  (m_axi_bready),
        .m_axi_araddr  (m_axi_araddr),
        .m_axi_arprot  (m_axi_arprot),
        .m_axi_arsize  (m_axi_arsize),
        .m_axi_arvalid (m_axi_arvalid),
        .m_axi_arready (m_axi_arready),
        .m_axi_rdata   (m_axi_rdata),
        .m_axi_rresp   (m_axi_rresp),
        .m_axi_rvalid  (m_axi_rvalid),
        .m_axi_rready  (m_axi_rready)
    );

    wire        mem_read;
    wire        mem_write;
    wire [31:0] mem_addr;
    wire [31:0] mem_wdata;
    wire [3:0]  mem_wstrb;
    wire [31:0] mem_rdata;

    axi4_lite_slave u_axi_slave (
        .clk           (cpu_clk),
        .rst_n         (bus_rst_n),
        .s_axi_awaddr  (m_axi_awaddr),
        .s_axi_awprot  (m_axi_awprot),
        .s_axi_awsize  (m_axi_awsize),
        .s_axi_awvalid (m_axi_awvalid),
        .s_axi_awready (m_axi_awready),
        .s_axi_wdata   (m_axi_wdata),
        .s_axi_wstrb   (m_axi_wstrb),
        .s_axi_wvalid  (m_axi_wvalid),
        .s_axi_wready  (m_axi_wready),
        .s_axi_bresp   (m_axi_bresp),
        .s_axi_bvalid  (m_axi_bvalid),
        .s_axi_bready  (m_axi_bready),
        .s_axi_araddr  (m_axi_araddr),
        .s_axi_arprot  (m_axi_arprot),
        .s_axi_arsize  (m_axi_arsize),
        .s_axi_arvalid (m_axi_arvalid),
        .s_axi_arready (m_axi_arready),
        .s_axi_rdata   (m_axi_rdata),
        .s_axi_rresp   (m_axi_rresp),
        .s_axi_rvalid  (m_axi_rvalid),
        .s_axi_rready  (m_axi_rready),
        .mem_read      (mem_read),
        .mem_write     (mem_write),
        .mem_addr      (mem_addr),
        .mem_wdata     (mem_wdata),
        .mem_wstrb     (mem_wstrb),
        .mem_rdata     (mem_rdata)
    );

    // The AXI upgrade preserves the complete software-visible address map.
    // Data BRAM: 0x00100000-0x0011FFFF, 128 KiB.
    // Character VRAM: 0x00200000-0x00200FFF, 4096 bytes.
    wire ram_sel = (mem_addr[31:17] == 15'd8);
    wire char_sel = (mem_addr[31:12] == 20'h00200);
    wire display_ctrl_sel = (mem_addr == 32'h0020F000);
    wire display_base_sel = (mem_addr == 32'h0020F004);
    wire kbd_sel = (mem_addr[31:12] == 20'h00300);
    wire timer_sel = (mem_addr[31:12] == 20'h00400);
    wire ddr_status_sel = (mem_addr == 32'h00500000);
    wire ddr_debug_sel = (mem_addr == 32'h00500004);
    wire ddr_cache_sel = (mem_addr == 32'h00500008);
    wire ddr_cache_invalidate_sel = (mem_addr == 32'h0050000c);
    wire ddr_icache_invalidate_sel = (mem_addr == 32'h00500010);
    wire ddr_icache_sel = (mem_addr == 32'h00500014);
    wire dma_sel = (mem_addr[31:12] == 20'h00900);
    wire audio_sel = (mem_addr[31:12] == 20'h00600);
    wire uart_stream_sel = (mem_addr[31:12] == 20'h00700);
    wire qspi_sel = (mem_addr[31:12] == 20'h00800);

    wire [31:0] ram_dataout;

    axi_dmem u_dmem (
        .clk        (cpu_clk),
        .read_en    (mem_read && ram_sel),
        .write_en   (mem_write && ram_sel),
        .addr       (mem_addr),
        .wdata      (mem_wdata),
        .wstrb      (mem_wstrb),
        .rdata      (ram_dataout),
        .debug_sel  (uart_cpuhalt),
        .debug_we   (uart_dwe),
        .debug_addr (uart_dataaddr),
        .debug_data (uart_mdata)
    );

    reg [7:0] selected_write_byte;
    always @(*) begin
        case (mem_addr[1:0])
            2'd0: selected_write_byte = mem_wdata[7:0];
            2'd1: selected_write_byte = mem_wdata[15:8];
            2'd2: selected_write_byte = mem_wdata[23:16];
            default: selected_write_byte = mem_wdata[31:24];
        endcase
    end

    // Character VRAM is byte addressed.  Replicating its read byte lets the
    // AXI master apply the same lane selection used for ordinary data BRAM.
    wire char_we = mem_write && char_sel && (|mem_wstrb);
    wire [7:0] char_dout;
    wire [7:0] vga_ascii;
    wire [11:0] vga_char_addr;

    char_vram u_char_vram (
        .clka  (cpu_clk),
        .ena   (char_sel),
        .wea   (char_we),
        .addra (mem_addr[11:0]),
        .dina  (selected_write_byte),
        .douta (char_dout),

        .clkb  (vga_clk),
        .enb   (1'b1),
        .web   (1'b0),
        .addrb (vga_char_addr),
        .dinb  (8'h00),
        .doutb (vga_ascii)
    );

    wire [31:0] char_dataout = {4{char_dout}};

    // Display mode at 0x0020F000 and DDR-local framebuffer base at 0x0020F004.
    // Each 1024*768 RGB332 buffer occupies 0x0c0000 bytes.
    reg display_mode;
    reg [31:0] graphics_framebuffer_base;

    always @(posedge cpu_clk) begin
        if (!sys_rst_n) begin
            display_mode <= 1'b0;
            graphics_framebuffer_base <= 32'h00800000;
        end else begin
            if (mem_write && display_ctrl_sel && (mem_wstrb == 4'b1111))
                display_mode <= mem_wdata[0];
            if (mem_write && display_base_sel && (mem_wstrb == 4'b1111))
                graphics_framebuffer_base <= mem_wdata;
        end
    end

    // 1024x768 RGB332 framebuffers start at CPU 0x10800000, DDR offset 8 MiB.
    // The VGA reader has its own full-AXI port into the DDR interconnect.
    wire [31:0] vga_araddr;
    wire        vga_arvalid;
    wire        vga_arready;
    wire [31:0] vga_rdata;
    wire        vga_rlast;
    wire        vga_rvalid;
    wire        vga_rready;

    // Keyboard MMIO:
    // 0x00300000: pop one event; bits 7:0 ASCII, bits 10:8 key type.
    // 0x00300004: bits 4:0 queued event count, bit 8 overflow.
    wire key_event;
    wire [2:0] key_type;
    wire [7:0] key_ascii;
    wire [4:0] kbd_count;
    wire kbd_overflow;

    keyboard_event u_keyboard_event (
        .clk       (cpu_clk),
        .rst_n     (sys_rst_n),
        .ps2_clk   (PS2_CLK),
        .ps2_data  (PS2_DATA),
        .key_event (key_event),
        .key_type  (key_type),
        .key_ascii (key_ascii)
    );

    // mem_read is a pulse, so a slow AXI transaction cannot pop extra events.
    wire kbd_pop = mem_read && kbd_sel && (mem_addr[3:0] == 4'h0);
    wire [31:0] kbd_read_data;

    keyboard_fifo u_keyboard_fifo (
        .clk       (cpu_clk),
        .rst_n     (sys_rst_n),
        .key_event (key_event),
        .key_type  (key_type),
        .key_ascii (key_ascii),
        .pop       (kbd_pop),
        .read_data (kbd_read_data),
        .count     (kbd_count),
        .overflow  (kbd_overflow)
    );

    reg [31:0] kbd_dataout;
    always @(*) begin
        case (mem_addr[3:0])
            4'h0: kbd_dataout = kbd_read_data;
            4'h4: kbd_dataout = {23'b0, kbd_overflow, 3'b000, kbd_count};
            default: kbd_dataout = 32'b0;
        endcase
    end

    // Read-only millisecond timer at 0x00400000.
    wire [31:0] timer_milliseconds;

    timer_mmio u_timer_mmio (
        .clk          (cpu_clk),
        .rst_n        (sys_rst_n),
        .milliseconds (timer_milliseconds)
    );

    // Binary UART stream: 0x00700000 control, 0x00700004 data/pop,
    // 0x00700008 FIFO status. It is independent of the ASCII HEX debugger.
    assign uart_stream_pop = mem_read && uart_stream_sel &&
                             (mem_addr[3:0] == 4'h4);

    always @(posedge cpu_clk) begin
        if (!sys_rst_n)
            uart_stream_enable <= 1'b0;
        else if (uart_stream_autostart)
            uart_stream_enable <= 1'b1;
        else if (mem_write && uart_stream_sel &&
                 (mem_addr[3:0] == 4'h0) && (mem_wstrb == 4'b1111))
            uart_stream_enable <= mem_wdata[0];
    end

    wire [31:0] uart_stream_dataout =
        (mem_addr[3:0] == 4'h0) ? {31'b0, uart_stream_enable} :
        (mem_addr[3:0] == 4'h4) ? {24'b0, uart_stream_data} :
        (mem_addr[3:0] == 4'h8) ?
            {22'b0, uart_stream_overflow, uart_stream_count} :
        (mem_addr[3:0] == 4'hc) ? {31'b0, uart_stream_tx_ready} : 32'b0;

    // QSPI Flash at 0x00800000: CS control, transfer data, status, clock rate.
    wire qspi_control_write = mem_write && qspi_sel &&
                              (mem_addr[3:0] == 4'h0) &&
                              (mem_wstrb == 4'b1111);
    wire qspi_data_write = mem_write && qspi_sel &&
                           (mem_addr[3:0] == 4'h4) &&
                           (mem_wstrb == 4'b1111);
    wire qspi_rate_write = mem_write && qspi_sel &&
                           (mem_addr[3:0] == 4'hc) &&
                           (mem_wstrb == 4'b1111);
    wire qspi_mosi;
    wire qspi_sck;
    wire qspi_cs_n;
    wire [31:0] qspi_dataout;

    qspi_spi_master u_qspi_spi_master (
        .clk           (cpu_clk),
        .rst_n         (sys_rst_n),
        .control_write (qspi_control_write),
        .data_write    (qspi_data_write),
        .rate_write    (qspi_rate_write),
        .write_data    (mem_wdata),
        .read_select   (mem_addr[3:0]),
        .miso          (QSPI_DQ[1]),
        .mosi          (qspi_mosi),
        .sck           (qspi_sck),
        .cs_n          (qspi_cs_n),
        .read_data     (qspi_dataout)
    );

    // CCLK is a configuration pin rather than an ordinary user I/O on A7.
    STARTUPE2 #(
        .PROG_USR("FALSE"),
        .SIM_CCLK_FREQ(0.0)
    ) u_qspi_startupe2 (
        .CFGCLK(),
        .CFGMCLK(),
        .EOS(),
        .PREQ(),
        .CLK(1'b0),
        .GSR(1'b0),
        .GTS(1'b0),
        .KEYCLEARB(1'b0),
        .PACK(1'b0),
        .USRCCLKO(qspi_sck),
        .USRCCLKTS(1'b0),
        .USRDONEO(1'b1),
        .USRDONETS(1'b1)
    );

    assign QSPI_CSN   = qspi_cs_n;
    assign QSPI_DQ[0] = qspi_mosi;
    assign QSPI_DQ[1] = 1'bz;
    assign QSPI_DQ[2] = 1'b1;
    assign QSPI_DQ[3] = 1'b1;

    // Audio at 0x00600000: control/status; 0x00600004: sample divider;
    // 0x00600008: CPU 16-bit FIFO write. Status bit 0 play, bit 1 refill,
    // bit 2 sticky underrun, bits 31:16 free FIFO entries.
    wire audio_playing;
    wire audio_sample_request;
    wire [31:0] audio_status;
    wire aud_pwm_logic;
    wire audio_control_write = mem_write && audio_sel &&
                               (mem_addr[3:0] == 4'h0) &&
                               (mem_wstrb == 4'b1111);
    wire audio_rate_write = mem_write && audio_sel &&
                            (mem_addr[3:0] == 4'h4) &&
                            (mem_wstrb == 4'b1111);
    wire audio_sample_write = mem_write && audio_sel &&
                              (mem_addr[3:0] == 4'h8) &&
                              (mem_wstrb == 4'b1111);

    music_player u_music_player (
        .clk           (cpu_clk),
        .rst_n         (sys_rst_n),
        .control_write (audio_control_write),
        .control_data  (mem_wdata),
        .rate_write    (audio_rate_write),
        .rate_data     (mem_wdata),
        .sample_write  (audio_sample_write),
        .sample_data   (mem_wdata[15:0]),
        .playing       (audio_playing),
        .sample_request (audio_sample_request),
        .status        (audio_status),
        .AUD_PWM       (aud_pwm_logic),
        .AUD_SD        (AUD_SD)
    );

    // Nexys A7 requires an open-drain PWM source: drive zero low and release
    // one as high-Z.  The board pulls the released level up to its clean analog
    // 3.3 V rail; a push-pull FPGA high would bypass that intended source.
    assign AUD_PWM = aud_pwm_logic ? 1'bz : 1'b0;

    assign mem_rdata = char_sel ? char_dataout :
                       ram_sel ? ram_dataout :
                       kbd_sel ? kbd_dataout :
                       timer_sel ? timer_milliseconds :
                       ddr_status_sel ? {31'b0, ddr_calib_cpu} :
                       ddr_debug_sel ? ddr_debug_status :
                       ddr_cache_sel ? ddr_cache_status :
                       ddr_icache_sel ? ddr_icache_status :
                       dma_sel ? dma_read_data :
                       uart_stream_sel ? uart_stream_dataout :
                       qspi_sel ? qspi_dataout :
                       audio_sel ? audio_status :
                       display_ctrl_sel ? {31'b0, display_mode} :
                       display_base_sel ? graphics_framebuffer_base : 32'b0;

    // DDR2 requests carry a MIG-local offset: CPU 0x10000000 maps to DDR 0.
    // Until calibration completes, req is held low and the CPU remains able to
    // use every non-DDR peripheral and read the status register above.
    ddr2_axi u_ddr2_axi (
        .cpu_clk     (cpu_clk),
        .cpu_rst_n   (bus_rst_n),
        .sys_rst_n   (sys_rst_n),
        .ddr_clk     (ddr_clk),
        .vga_clk     (vga_clk),
        .vga_araddr  (vga_araddr),
        .vga_arvalid (vga_arvalid),
        .vga_arready (vga_arready),
        .vga_rdata   (vga_rdata),
        .vga_rlast   (vga_rlast),
        .vga_rvalid  (vga_rvalid),
        .vga_rready  (vga_rready),
        .instr_req   (imem_ddr_sel && ddr_calib_cpu),
        .instr_addr  (imemaddr - 32'h10000000),
        .instr_ready (ddr_imemready),
        .instr_rdata (ddr_imemdataout),
        .debug_icache (ddr_icache_status),
        .icache_invalidate (mem_write && ddr_icache_invalidate_sel &&
                            (mem_wstrb == 4'b1111) && mem_wdata[0]),
        .req         (dmemvalid && ddr_sel && ddr_calib_cpu),
        .req_write   (dmemwe),
        .req_addr    (dmemaddr - 32'h10000000),
        .req_wdata   (dmemdatain),
        .req_op      (dmemop),
        .req_ready   (ddr_req_ready),
        .req_rdata   (ddr_req_rdata),
        .calib_done  (ddr_calib_cpu),
        .debug_status (ddr_debug_status),
        .debug_cache (ddr_cache_status),
        .dma_sel      (dma_sel),
        .dma_write    (mem_write && dma_sel && (mem_wstrb == 4'b1111)),
        .dma_addr     (mem_addr[7:0]),
        .dma_wdata    (mem_wdata),
        .dma_read_data (dma_read_data),
        .cache_invalidate (mem_write && ddr_cache_invalidate_sel &&
                           (mem_wstrb == 4'b1111) && mem_wdata[0]),
        .ddr2_addr   (ddr2_addr),
        .ddr2_ba     (ddr2_ba),
        .ddr2_ras_n  (ddr2_ras_n),
        .ddr2_cas_n  (ddr2_cas_n),
        .ddr2_we_n   (ddr2_we_n),
        .ddr2_ck_p   (ddr2_ck_p),
        .ddr2_ck_n   (ddr2_ck_n),
        .ddr2_cke    (ddr2_cke),
        .ddr2_cs_n   (ddr2_cs_n),
        .ddr2_dm     (ddr2_dm),
        .ddr2_odt    (ddr2_odt),
        .ddr2_dq     (ddr2_dq),
        .ddr2_dqs_p  (ddr2_dqs_p),
        .ddr2_dqs_n  (ddr2_dqs_n)
    );

    // Font ROM: one synchronous read cycle.
    wire [11:0] font_addr;
    wire [11:0] font_data;

    font_rom u_font_rom (
        .clka  (vga_clk),
        .addra (font_addr),
        .douta (font_data)
    );

    // VGA timing generator.
    wire [9:0] h_addr;
    wire [9:0] v_addr;
    wire       hsync_raw;
    wire       vsync_raw;
    wire       valid;
    wire [11:0] text_vga_data;
    wire [11:0] graphics_vga_data;
    wire [11:0] vga_data;
    wire [3:0] vga_r_raw;
    wire [3:0] vga_g_raw;
    wire [3:0] vga_b_raw;

    vga_ctrl u_vga_ctrl (
        .pclk     (vga_clk),
        .reset    (reset),
        .vga_data (vga_data),
        .h_addr   (h_addr),
        .v_addr   (v_addr),
        .hsync    (hsync_raw),
        .vsync    (vsync_raw),
        .valid    (valid),
        .vga_r    (vga_r_raw),
        .vga_g    (vga_g_raw),
        .vga_b    (vga_b_raw)
    );

    wire hsync_aligned;
    wire vsync_aligned;

    vga_char_renderer u_vga_char_renderer (
        .pclk           (vga_clk),
        .reset          (reset),
        .h_addr         (h_addr),
        .v_addr         (v_addr),
        .valid          (valid),
        .hsync_in       (hsync_raw),
        .vsync_in       (vsync_raw),
        .char_addr      (vga_char_addr),
        .char_ascii     (vga_ascii),
        .font_addr      (font_addr),
        .font_data      (font_data),
        .cursor_x       (7'd0),
        .cursor_y       (6'd0),
        .cursor_enable  (1'b0),
        .display_enable (sys_rst_n),
        .vga_data       (text_vga_data),
        .hsync          (hsync_aligned),
        .vsync          (vsync_aligned)
    );

    wire graphics_hsync;
    wire graphics_vsync;

    graphics_ddr_renderer u_graphics_renderer (
        .pclk             (vga_clk),
        .reset            (reset),
        .h_addr           (h_addr),
        .v_addr           (v_addr),
        .valid            (valid),
        .hsync_in         (hsync_raw),
        .vsync_in         (vsync_raw),
        .framebuffer_base (graphics_framebuffer_base),
        .m_axi_araddr     (vga_araddr),
        .m_axi_arvalid    (vga_arvalid),
        .m_axi_arready    (vga_arready),
        .m_axi_rdata      (vga_rdata),
        .m_axi_rlast      (vga_rlast),
        .m_axi_rvalid     (vga_rvalid),
        .m_axi_rready     (vga_rready),
        .vga_data         (graphics_vga_data),
        .hsync            (graphics_hsync),
        .vsync            (graphics_vsync)
    );

    // Synchronize the normally static display-mode selection into the VGA domain.
    reg display_mode_meta;
    reg display_mode_vga;

    always @(posedge vga_clk) begin
        if (reset) begin
            display_mode_meta <= 1'b0;
            display_mode_vga  <= 1'b0;
        end else begin
            display_mode_meta <= display_mode;
            display_mode_vga  <= display_mode_meta;
        end
    end

    assign vga_data = display_mode_vga ? graphics_vga_data : text_vga_data;

    assign VGA_R  = vga_r_raw;
    assign VGA_G  = vga_g_raw;
    assign VGA_B  = vga_b_raw;
    assign VGA_HS = display_mode_vga ? graphics_hsync : hsync_aligned;
    assign VGA_VS = display_mode_vga ? graphics_vsync : vsync_aligned;

endmodule
