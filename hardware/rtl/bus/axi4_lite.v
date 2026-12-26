// Single-outstanding AXI4-Lite master for the RV32 data port.
// Loads are assembled here so every AXI slave returns an uninterpreted word.
module axi4_lite_master (
    input  wire        clk,
    input  wire        rst_n,

    input  wire        req,
    input  wire        req_write,
    input  wire [31:0] req_addr,
    input  wire [31:0] req_wdata,
    input  wire [2:0]  req_op,
    output wire        req_ready,
    output wire [31:0] req_rdata,

    output wire [31:0] m_axi_awaddr,
    output wire [2:0]  m_axi_awprot,
    output wire [2:0]  m_axi_awsize,
    output wire        m_axi_awvalid,
    input  wire        m_axi_awready,

    output wire [31:0] m_axi_wdata,
    output wire [3:0]  m_axi_wstrb,
    output wire        m_axi_wvalid,
    input  wire        m_axi_wready,

    input  wire [1:0]  m_axi_bresp,
    input  wire        m_axi_bvalid,
    output wire        m_axi_bready,

    output wire [31:0] m_axi_araddr,
    output wire [2:0]  m_axi_arprot,
    output wire [2:0]  m_axi_arsize,
    output wire        m_axi_arvalid,
    input  wire        m_axi_arready,

    input  wire [31:0] m_axi_rdata,
    input  wire [1:0]  m_axi_rresp,
    input  wire        m_axi_rvalid,
    output wire        m_axi_rready
);
    localparam [1:0] STATE_IDLE  = 2'd0;
    localparam [1:0] STATE_WRITE = 2'd1;
    localparam [1:0] STATE_READ  = 2'd2;
    localparam [1:0] STATE_DONE  = 2'd3;

    reg [1:0]  state;
    reg [31:0] saved_addr;
    reg [31:0] saved_wdata;
    reg [2:0]  saved_op;
    reg        aw_pending;
    reg        w_pending;
    reg        ar_pending;
    reg [31:0] read_result;

    reg [31:0] write_data_aligned;
    reg [3:0]  write_strobe;
    wire [31:0] shifted_read_data =
        m_axi_rdata >> {saved_addr[1:0], 3'b000};
    wire [7:0] selected_byte = shifted_read_data[7:0];
    wire [15:0] selected_half = shifted_read_data[15:0];
    reg [31:0] extended_read_data;

    assign req_ready = (state == STATE_DONE);
    assign req_rdata = read_result;

    assign m_axi_awaddr  = saved_addr;
    assign m_axi_awprot  = 3'b000;
    assign m_axi_awsize  = saved_op[1:0];
    assign m_axi_awvalid = (state == STATE_WRITE) && aw_pending;
    assign m_axi_wdata   = write_data_aligned;
    assign m_axi_wstrb   = write_strobe;
    assign m_axi_wvalid  = (state == STATE_WRITE) && w_pending;
    assign m_axi_bready  = (state == STATE_WRITE);

    assign m_axi_araddr  = saved_addr;
    assign m_axi_arprot  = 3'b000;
    assign m_axi_arsize  = saved_op[1:0];
    assign m_axi_arvalid = (state == STATE_READ) && ar_pending;
    assign m_axi_rready  = (state == STATE_READ);

    // Unused response bits are intentionally accepted.  The current system
    // has no privileged accesses or bus-error exception path.
    wire unused_response = &{1'b0, m_axi_bresp, m_axi_rresp};

    always @(*) begin
        write_data_aligned = saved_wdata;
        write_strobe = 4'b1111;

        case (saved_op)
            3'b000: begin
                write_data_aligned = {4{saved_wdata[7:0]}};
                write_strobe = 4'b0001 << saved_addr[1:0];
            end
            3'b001: begin
                write_data_aligned = {2{saved_wdata[15:0]}};
                write_strobe = saved_addr[1] ? 4'b1100 : 4'b0011;
            end
            default: begin
                write_data_aligned = saved_wdata;
                write_strobe = 4'b1111;
            end
        endcase
    end

    always @(*) begin
        case (saved_op)
            3'b000: extended_read_data = {{24{selected_byte[7]}}, selected_byte};
            3'b001: extended_read_data = {{16{selected_half[15]}}, selected_half};
            3'b010: extended_read_data = m_axi_rdata;
            3'b100: extended_read_data = {24'b0, selected_byte};
            3'b101: extended_read_data = {16'b0, selected_half};
            default: extended_read_data = 32'b0;
        endcase
    end

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state        <= STATE_IDLE;
            saved_addr   <= 32'b0;
            saved_wdata  <= 32'b0;
            saved_op     <= 3'b0;
            aw_pending   <= 1'b0;
            w_pending    <= 1'b0;
            ar_pending   <= 1'b0;
            read_result  <= 32'b0;
        end else begin
            case (state)
                STATE_IDLE: begin
                    if (req) begin
                        saved_addr  <= req_addr;
                        saved_wdata <= req_wdata;
                        saved_op    <= req_op;

                        if (req_write) begin
                            aw_pending <= 1'b1;
                            w_pending  <= 1'b1;
                            state      <= STATE_WRITE;
                        end else begin
                            ar_pending <= 1'b1;
                            state      <= STATE_READ;
                        end
                    end
                end

                STATE_WRITE: begin
                    if (m_axi_awvalid && m_axi_awready)
                        aw_pending <= 1'b0;
                    if (m_axi_wvalid && m_axi_wready)
                        w_pending <= 1'b0;
                    if (m_axi_bvalid)
                        state <= STATE_DONE;
                end

                STATE_READ: begin
                    if (m_axi_arvalid && m_axi_arready)
                        ar_pending <= 1'b0;
                    if (m_axi_rvalid) begin
                        read_result <= extended_read_data;
                        state <= STATE_DONE;
                    end
                end

                // DONE lasts through the CPU falling edge.  Returning through
                // IDLE also distinguishes back-to-back memory instructions.
                default: begin
                    state <= STATE_IDLE;
                end
            endcase
        end
    end
endmodule


// AXI4-Lite slave adapter for the existing memory-mapped peripherals.
// mem_read and mem_write are one-cycle pulses; mem_addr remains stable until
// the response has been returned.  Synchronous reads get a separate wait state.
module axi4_lite_slave (
    input  wire        clk,
    input  wire        rst_n,

    input  wire [31:0] s_axi_awaddr,
    input  wire [2:0]  s_axi_awprot,
    input  wire [2:0]  s_axi_awsize,
    input  wire        s_axi_awvalid,
    output wire        s_axi_awready,

    input  wire [31:0] s_axi_wdata,
    input  wire [3:0]  s_axi_wstrb,
    input  wire        s_axi_wvalid,
    output wire        s_axi_wready,

    output wire [1:0]  s_axi_bresp,
    output wire        s_axi_bvalid,
    input  wire        s_axi_bready,

    input  wire [31:0] s_axi_araddr,
    input  wire [2:0]  s_axi_arprot,
    input  wire [2:0]  s_axi_arsize,
    input  wire        s_axi_arvalid,
    output wire        s_axi_arready,

    output wire [31:0] s_axi_rdata,
    output wire [1:0]  s_axi_rresp,
    output wire        s_axi_rvalid,
    input  wire        s_axi_rready,

    output wire        mem_read,
    output wire        mem_write,
    output wire [31:0] mem_addr,
    output wire [31:0] mem_wdata,
    output wire [3:0]  mem_wstrb,
    input  wire [31:0] mem_rdata
);
    localparam [2:0] STATE_IDLE        = 3'd0;
    localparam [2:0] STATE_WRITE       = 3'd1;
    localparam [2:0] STATE_BRESP       = 3'd2;
    localparam [2:0] STATE_READ        = 3'd3;
    localparam [2:0] STATE_READ_WAIT   = 3'd4;
    localparam [2:0] STATE_RRESP       = 3'd5;

    reg [2:0]  state;
    reg [31:0] address_reg;
    reg [31:0] write_data_reg;
    reg [3:0]  write_strb_reg;
    reg [31:0] read_data_reg;
    reg        aw_received;
    reg        w_received;

    wire write_address_handshake = s_axi_awvalid && s_axi_awready;
    wire write_data_handshake = s_axi_wvalid && s_axi_wready;
    wire read_address_handshake = s_axi_arvalid && s_axi_arready;

    assign s_axi_awready = (state == STATE_IDLE) && !aw_received;
    assign s_axi_wready  = (state == STATE_IDLE) && !w_received;
    assign s_axi_arready = (state == STATE_IDLE) &&
                           !aw_received && !w_received &&
                           !s_axi_awvalid && !s_axi_wvalid;
    assign s_axi_bresp   = 2'b00;
    assign s_axi_bvalid  = (state == STATE_BRESP);
    assign s_axi_rdata   = read_data_reg;
    assign s_axi_rresp   = 2'b00;
    assign s_axi_rvalid  = (state == STATE_RRESP);

    assign mem_read  = (state == STATE_READ);
    assign mem_write = (state == STATE_WRITE);
    assign mem_addr  = address_reg;
    assign mem_wdata = write_data_reg;
    assign mem_wstrb = write_strb_reg;

    wire unused_attributes = &{1'b0, s_axi_awprot, s_axi_awsize,
                               s_axi_arprot, s_axi_arsize};

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state          <= STATE_IDLE;
            address_reg    <= 32'b0;
            write_data_reg <= 32'b0;
            write_strb_reg <= 4'b0;
            read_data_reg  <= 32'b0;
            aw_received    <= 1'b0;
            w_received     <= 1'b0;
        end else begin
            case (state)
                STATE_IDLE: begin
                    if (write_address_handshake) begin
                        address_reg <= s_axi_awaddr;
                        aw_received <= 1'b1;
                    end
                    if (write_data_handshake) begin
                        write_data_reg <= s_axi_wdata;
                        write_strb_reg <= s_axi_wstrb;
                        w_received <= 1'b1;
                    end

                    if ((aw_received || write_address_handshake) &&
                        (w_received || write_data_handshake)) begin
                        state <= STATE_WRITE;
                    end else if (read_address_handshake) begin
                        address_reg <= s_axi_araddr;
                        state <= STATE_READ;
                    end
                end

                STATE_WRITE: begin
                    aw_received <= 1'b0;
                    w_received  <= 1'b0;
                    state <= STATE_BRESP;
                end

                STATE_BRESP: begin
                    if (s_axi_bready)
                        state <= STATE_IDLE;
                end

                STATE_READ: begin
                    state <= STATE_READ_WAIT;
                end

                STATE_READ_WAIT: begin
                    read_data_reg <= mem_rdata;
                    state <= STATE_RRESP;
                end

                STATE_RRESP: begin
                    if (s_axi_rready)
                        state <= STATE_IDLE;
                end

                default: begin
                    state       <= STATE_IDLE;
                    aw_received <= 1'b0;
                    w_received  <= 1'b0;
                end
            endcase
        end
    end
endmodule


// Raw-word data BRAM with AXI-aligned write data and byte strobes.
// The UART debugger retains exclusive port-A access while the CPU is halted.
module axi_dmem (
    input  wire        clk,
    input  wire        read_en,
    input  wire        write_en,
    input  wire [31:0] addr,
    input  wire [31:0] wdata,
    input  wire [3:0]  wstrb,
    output wire [31:0] rdata,

    input  wire        debug_sel,
    input  wire        debug_we,
    input  wire [31:0] debug_addr,
    input  wire [31:0] debug_data
);
    data_bram my_testmem (
        .addra (debug_sel ? debug_addr[16:2] : addr[16:2]),
        .clka  (clk),
        .dina  (debug_sel ? debug_data : wdata),
        .ena   (debug_sel ? debug_we : write_en),
        .wea   (debug_sel ? {4{debug_we}} : wstrb),

        .addrb (addr[16:2]),
        .clkb  (clk),
        .doutb (rdata),
        .enb   (read_en && !debug_sel)
    );
endmodule


// CPU-side 32-bit AXI4-Lite to MIG 64-bit AXI4 DDR2 bridge.
// The interconnect performs width conversion and the 50 MHz to ui_clk CDC.
module ddr2_axi (
    input  wire        cpu_clk,
    input  wire        cpu_rst_n,
    input  wire        sys_rst_n,
    input  wire        ddr_clk,
    input  wire        vga_clk,

    // Dedicated read-only AXI4 channel for 1024-byte VGA scanline bursts.
    input  wire [31:0] vga_araddr,
    input  wire        vga_arvalid,
    output wire        vga_arready,
    output wire [31:0] vga_rdata,
    output wire        vga_rlast,
    output wire        vga_rvalid,
    input  wire        vga_rready,

    // Dedicated read-only instruction-fill channel (interconnect S03).
    input  wire        instr_req,
    input  wire [31:0] instr_addr,
    output wire        instr_ready,
    output wire [31:0] instr_rdata,
    output wire [31:0] debug_icache,
    input  wire        icache_invalidate,

    input  wire        req,
    input  wire        req_write,
    input  wire [31:0] req_addr,
    input  wire [31:0] req_wdata,
    input  wire [2:0]  req_op,
    output wire        req_ready,
    output wire [31:0] req_rdata,
    output wire        calib_done,
    output wire [31:0] debug_status,
    output wire [31:0] debug_cache,

    // Generic DMA MMIO and explicit D-Cache coherence control.
    input  wire        dma_sel,
    input  wire        dma_write,
    input  wire [7:0]  dma_addr,
    input  wire [31:0] dma_wdata,
    output wire [31:0] dma_read_data,
    input  wire        cache_invalidate,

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
    // CPU-side AXI4-Lite signals.  Burst and ID fields are tied off at the
    // full-AXI slave port of the interconnect.
    wire [31:0] s00_awaddr;
    wire [2:0]  s00_awprot;
    wire [2:0]  s00_awsize;
    wire        s00_awvalid;
    wire        s00_awready;
    wire [31:0] s00_wdata;
    wire [3:0]  s00_wstrb;
    wire        s00_wvalid;
    wire        s00_wready;
    wire [1:0]  s00_bresp;
    wire        s00_bvalid;
    wire        s00_bready;
    wire [31:0] s00_araddr;
    wire [2:0]  s00_arprot;
    wire [2:0]  s00_arsize;
    wire        s00_arvalid;
    wire        s00_arready;
    wire [31:0] s00_rdata;
    wire [1:0]  s00_rresp;
    wire        s00_rvalid;
    wire        s00_rready;

    wire [15:0] cache_hit_count;
    wire [15:0] cache_miss_count;

    // Third interconnect master: copy/fill/PackBits DMA in the CPU clock domain.
    wire [31:0] s02_awaddr;
    wire [7:0]  s02_awlen;
    wire [2:0]  s02_awsize;
    wire [1:0]  s02_awburst;
    wire        s02_awvalid;
    wire        s02_awready;
    wire [31:0] s02_wdata;
    wire [3:0]  s02_wstrb;
    wire        s02_wlast;
    wire        s02_wvalid;
    wire        s02_wready;
    wire [1:0]  s02_bresp;
    wire        s02_bvalid;
    wire        s02_bready;
    wire [31:0] s02_araddr;
    wire [7:0]  s02_arlen;
    wire [2:0]  s02_arsize;
    wire [1:0]  s02_arburst;
    wire        s02_arvalid;
    wire        s02_arready;
    wire [31:0] s02_rdata;
    wire [1:0]  s02_rresp;
    wire        s02_rlast;
    wire        s02_rvalid;
    wire        s02_rready;

    // Fourth interconnect slave port: read-only instruction cache refills.
    wire [31:0] s03_araddr;
    wire [2:0]  s03_arprot;
    wire [2:0]  s03_arsize;
    wire        s03_arvalid;
    wire        s03_arready;
    wire [31:0] s03_rdata;
    wire [1:0]  s03_rresp;
    wire        s03_rvalid;
    wire        s03_rready;
    wire [15:0] icache_hit_count;
    wire [15:0] icache_miss_count;

    icache u_icache (
        .clk           (cpu_clk),
        .rst_n         (cpu_rst_n),
        .invalidate    (icache_invalidate),
        .req           (instr_req),
        .req_addr      (instr_addr),
        .req_ready     (instr_ready),
        .req_rdata     (instr_rdata),
        .m_axi_araddr  (s03_araddr),
        .m_axi_arprot  (s03_arprot),
        .m_axi_arsize  (s03_arsize),
        .m_axi_arvalid (s03_arvalid),
        .m_axi_arready (s03_arready),
        .m_axi_rdata   (s03_rdata),
        .m_axi_rresp   (s03_rresp),
        .m_axi_rvalid  (s03_rvalid),
        .m_axi_rready  (s03_rready),
        .hit_count     (icache_hit_count),
        .miss_count    (icache_miss_count)
    );

    assign debug_icache = {icache_hit_count, icache_miss_count};

    generic_dma u_generic_dma (
        .clk           (cpu_clk),
        .rst_n         (cpu_rst_n),
        .reg_write     (dma_write && dma_sel),
        .reg_addr      (dma_addr),
        .reg_wdata     (dma_wdata),
        .reg_rdata     (dma_read_data),
        .m_axi_awaddr  (s02_awaddr),
        .m_axi_awlen   (s02_awlen),
        .m_axi_awsize  (s02_awsize),
        .m_axi_awburst (s02_awburst),
        .m_axi_awvalid (s02_awvalid),
        .m_axi_awready (s02_awready),
        .m_axi_wdata   (s02_wdata),
        .m_axi_wstrb   (s02_wstrb),
        .m_axi_wlast   (s02_wlast),
        .m_axi_wvalid  (s02_wvalid),
        .m_axi_wready  (s02_wready),
        .m_axi_bresp   (s02_bresp),
        .m_axi_bvalid  (s02_bvalid),
        .m_axi_bready  (s02_bready),
        .m_axi_araddr  (s02_araddr),
        .m_axi_arlen   (s02_arlen),
        .m_axi_arsize  (s02_arsize),
        .m_axi_arburst (s02_arburst),
        .m_axi_arvalid (s02_arvalid),
        .m_axi_arready (s02_arready),
        .m_axi_rdata   (s02_rdata),
        .m_axi_rresp   (s02_rresp),
        .m_axi_rlast   (s02_rlast),
        .m_axi_rvalid  (s02_rvalid),
        .m_axi_rready  (s02_rready)
    );

    // Cache DDR reads only.  MMIO and on-chip BRAM keep their original path;
    // writes remain write-through so the VGA port always sees current data.
    dcache u_dcache (
        .clk           (cpu_clk),
        .rst_n         (cpu_rst_n),
        .invalidate    (cache_invalidate),
        .req           (req),
        .req_write     (req_write),
        .req_addr      (req_addr),
        .req_wdata     (req_wdata),
        .req_op        (req_op),
        .req_ready     (req_ready),
        .req_rdata     (req_rdata),
        .hit_count     (cache_hit_count),
        .miss_count    (cache_miss_count),
        .m_axi_awaddr  (s00_awaddr),
        .m_axi_awprot  (s00_awprot),
        .m_axi_awsize  (s00_awsize),
        .m_axi_awvalid (s00_awvalid),
        .m_axi_awready (s00_awready),
        .m_axi_wdata   (s00_wdata),
        .m_axi_wstrb   (s00_wstrb),
        .m_axi_wvalid  (s00_wvalid),
        .m_axi_wready  (s00_wready),
        .m_axi_bresp   (s00_bresp),
        .m_axi_bvalid  (s00_bvalid),
        .m_axi_bready  (s00_bready),
        .m_axi_araddr  (s00_araddr),
        .m_axi_arprot  (s00_arprot),
        .m_axi_arsize  (s00_arsize),
        .m_axi_arvalid (s00_arvalid),
        .m_axi_arready (s00_arready),
        .m_axi_rdata   (s00_rdata),
        .m_axi_rresp   (s00_rresp),
        .m_axi_rvalid  (s00_rvalid),
        .m_axi_rready  (s00_rready)
    );

    // MIG-side full AXI4 signals.  This interconnect version exposes 4-bit
    // master IDs although the MIG slave has one-bit IDs.
    wire [3:0]  m00_awid;
    wire [31:0] m00_awaddr;
    wire [7:0]  m00_awlen;
    wire [2:0]  m00_awsize;
    wire [1:0]  m00_awburst;
    wire        m00_awlock;
    wire [3:0]  m00_awcache;
    wire [2:0]  m00_awprot;
    wire [3:0]  m00_awqos;
    wire        m00_awvalid;
    wire        m00_awready;
    wire [63:0] m00_wdata;
    wire [7:0]  m00_wstrb;
    wire        m00_wlast;
    wire        m00_wvalid;
    wire        m00_wready;
    wire [0:0]  mig_bid;
    reg  [3:0]  m00_write_id;
    reg         m00_write_pending;
    wire        mig_awready;
    wire [1:0]  m00_bresp;
    wire        m00_bvalid;
    wire        m00_bready;
    wire [3:0]  m00_arid;
    wire [31:0] m00_araddr;
    wire [7:0]  m00_arlen;
    wire [2:0]  m00_arsize;
    wire [1:0]  m00_arburst;
    wire        m00_arlock;
    wire [3:0]  m00_arcache;
    wire [2:0]  m00_arprot;
    wire [3:0]  m00_arqos;
    wire        m00_arvalid;
    wire        m00_arready;
    wire [0:0]  mig_rid;
    reg  [3:0]  m00_read_id;
    reg         m00_read_pending;
    wire        mig_arready;
    wire [63:0] m00_rdata;
    wire [1:0]  m00_rresp;
    wire        m00_rlast;
    wire        m00_rvalid;
    wire        m00_rready;

    wire ui_clk;
    wire ui_clk_sync_rst;
    wire init_calib_complete;

    // Board-level diagnostics.  The counters and response codes are captured
    // on the CPU side; MIG handshake flags are stable before software reads
    // them and cross into cpu_clk through two-stage synchronizers.
    reg [1:0] last_bresp;
    reg [1:0] last_rresp;
    reg [7:0] write_count;
    reg [7:0] read_count;
    reg       req_seen;
    reg       last_req_write;
    reg [4:0] mig_seen;
    (* ASYNC_REG = "TRUE" *) reg [4:0] mig_seen_meta;
    (* ASYNC_REG = "TRUE" *) reg [4:0] mig_seen_sync;

    always @(posedge cpu_clk or negedge cpu_rst_n) begin
        if (!cpu_rst_n) begin
            last_bresp   <= 2'b00;
            last_rresp   <= 2'b00;
            write_count  <= 8'b0;
            read_count   <= 8'b0;
            req_seen     <= 1'b0;
            last_req_write <= 1'b0;
            mig_seen_meta <= 5'b0;
            mig_seen_sync <= 5'b0;
        end else begin
            mig_seen_meta <= mig_seen;
            mig_seen_sync <= mig_seen_meta;
            if (req) begin
                req_seen      <= 1'b1;
                last_req_write <= req_write;
            end
            if (s00_bvalid && s00_bready) begin
                last_bresp  <= s00_bresp;
                write_count <= write_count + 1'b1;
            end
            if (s00_rvalid && s00_rready) begin
                last_rresp <= s00_rresp;
                read_count <= read_count + 1'b1;
            end
        end
    end

    // The interconnect's issuing limit is per slave thread, so requests from
    // different masters can still overlap at M00.  MIG has only one-bit IDs:
    // serialize each direction from address acceptance through its final
    // response so the saved four-bit routing ID always belongs to this burst.
    assign m00_awready = mig_awready && !m00_write_pending;
    assign m00_arready = mig_arready && !m00_read_pending;

    always @(posedge ui_clk) begin
        if (ui_clk_sync_rst) begin
            mig_seen <= 5'b0;
            m00_write_id <= 4'b0;
            m00_read_id <= 4'b0;
            m00_write_pending <= 1'b0;
            m00_read_pending <= 1'b0;
        end else begin
            if (m00_awvalid && m00_awready) begin
                mig_seen[0] <= 1'b1;
                m00_write_id <= m00_awid;
                m00_write_pending <= 1'b1;
            end
            if (m00_wvalid  && m00_wready)  mig_seen[1] <= 1'b1;
            if (m00_bvalid  && m00_bready) begin
                mig_seen[2] <= 1'b1;
                m00_write_pending <= 1'b0;
            end
            if (m00_arvalid && m00_arready) begin
                mig_seen[3] <= 1'b1;
                m00_read_id <= m00_arid;
                m00_read_pending <= 1'b1;
            end
            if (m00_rvalid && m00_rready) begin
                mig_seen[4] <= 1'b1;
                if (m00_rlast)
                    m00_read_pending <= 1'b0;
            end
        end
    end

    wire unused_mig_ids = &{1'b0, mig_bid, mig_rid};

    // [31:28] fixed version D; [27:24] reads; [23:16] writes;
    // [10] last request is write; [9] request seen; [8:7] RRESP;
    // [6:5] BRESP; [4:0] MIG AW/W/B/AR/R handshake flags.
    assign debug_status = {4'hd, read_count[3:0], write_count, 5'b0,
                           last_req_write, req_seen,
                           last_rresp, last_bresp, mig_seen_sync};
    assign debug_cache = {cache_hit_count, cache_miss_count};

    axi_interconnect_0 u_ddr_interconnect (
        .INTERCONNECT_ACLK       (cpu_clk),
        .INTERCONNECT_ARESETN    (cpu_rst_n),
        .S00_AXI_ARESET_OUT_N    (),
        .S00_AXI_ACLK            (cpu_clk),
        .S00_AXI_AWID            (1'b0),
        .S00_AXI_AWADDR          (s00_awaddr),
        .S00_AXI_AWLEN           (8'b0),
        .S00_AXI_AWSIZE          (s00_awsize),
        .S00_AXI_AWBURST         (2'b01),
        .S00_AXI_AWLOCK          (1'b0),
        .S00_AXI_AWCACHE         (4'b0000),
        .S00_AXI_AWPROT          (s00_awprot),
        .S00_AXI_AWQOS           (4'b0000),
        .S00_AXI_AWVALID         (s00_awvalid),
        .S00_AXI_AWREADY         (s00_awready),
        .S00_AXI_WDATA           (s00_wdata),
        .S00_AXI_WSTRB           (s00_wstrb),
        .S00_AXI_WLAST           (s00_wvalid),
        .S00_AXI_WVALID          (s00_wvalid),
        .S00_AXI_WREADY          (s00_wready),
        .S00_AXI_BID             (),
        .S00_AXI_BRESP           (s00_bresp),
        .S00_AXI_BVALID          (s00_bvalid),
        .S00_AXI_BREADY          (s00_bready),
        .S00_AXI_ARID            (1'b0),
        .S00_AXI_ARADDR          (s00_araddr),
        .S00_AXI_ARLEN           (8'b0),
        .S00_AXI_ARSIZE          (s00_arsize),
        .S00_AXI_ARBURST         (2'b01),
        .S00_AXI_ARLOCK          (1'b0),
        .S00_AXI_ARCACHE         (4'b0000),
        .S00_AXI_ARPROT          (s00_arprot),
        .S00_AXI_ARQOS           (4'b0000),
        .S00_AXI_ARVALID         (s00_arvalid),
        .S00_AXI_ARREADY         (s00_arready),
        .S00_AXI_RID             (),
        .S00_AXI_RDATA           (s00_rdata),
        .S00_AXI_RRESP           (s00_rresp),
        .S00_AXI_RLAST           (),
        .S00_AXI_RVALID          (s00_rvalid),
        .S00_AXI_RREADY          (s00_rready),
        .S01_AXI_ARESET_OUT_N  (),
        .S01_AXI_ACLK          (vga_clk),
        .S01_AXI_AWID          (1'b0),
        .S01_AXI_AWADDR        (32'b0),
        .S01_AXI_AWLEN         (8'b0),
        .S01_AXI_AWSIZE        (3'b010),
        .S01_AXI_AWBURST       (2'b01),
        .S01_AXI_AWLOCK        (1'b0),
        .S01_AXI_AWCACHE       (4'b0000),
        .S01_AXI_AWPROT        (3'b000),
        .S01_AXI_AWQOS         (4'b0000),
        .S01_AXI_AWVALID       (1'b0),
        .S01_AXI_AWREADY       (),
        .S01_AXI_WDATA         (32'b0),
        .S01_AXI_WSTRB         (4'b0),
        .S01_AXI_WLAST         (1'b0),
        .S01_AXI_WVALID        (1'b0),
        .S01_AXI_WREADY        (),
        .S01_AXI_BID           (),
        .S01_AXI_BRESP         (),
        .S01_AXI_BVALID        (),
        .S01_AXI_BREADY        (1'b0),
        .S01_AXI_ARID          (1'b0),
        .S01_AXI_ARADDR        (vga_araddr),
        .S01_AXI_ARLEN         (8'd255),
        .S01_AXI_ARSIZE        (3'b010),
        .S01_AXI_ARBURST       (2'b01),
        .S01_AXI_ARLOCK        (1'b0),
        .S01_AXI_ARCACHE       (4'b0000),
        .S01_AXI_ARPROT        (3'b000),
        .S01_AXI_ARQOS         (4'b0000),
        .S01_AXI_ARVALID       (vga_arvalid),
        .S01_AXI_ARREADY       (vga_arready),
        .S01_AXI_RID           (),
        .S01_AXI_RDATA         (vga_rdata),
        .S01_AXI_RRESP         (),
        .S01_AXI_RLAST         (vga_rlast),
        .S01_AXI_RVALID        (vga_rvalid),
        .S01_AXI_RREADY        (vga_rready),
        .S02_AXI_ARESET_OUT_N  (),
        .S02_AXI_ACLK          (cpu_clk),
        .S02_AXI_AWID          (1'b0),
        .S02_AXI_AWADDR        (s02_awaddr),
        .S02_AXI_AWLEN         (s02_awlen),
        .S02_AXI_AWSIZE        (s02_awsize),
        .S02_AXI_AWBURST       (s02_awburst),
        .S02_AXI_AWLOCK        (1'b0),
        .S02_AXI_AWCACHE       (4'b0000),
        .S02_AXI_AWPROT        (3'b000),
        .S02_AXI_AWQOS         (4'b0000),
        .S02_AXI_AWVALID       (s02_awvalid),
        .S02_AXI_AWREADY       (s02_awready),
        .S02_AXI_WDATA         (s02_wdata),
        .S02_AXI_WSTRB         (s02_wstrb),
        .S02_AXI_WLAST         (s02_wlast),
        .S02_AXI_WVALID        (s02_wvalid),
        .S02_AXI_WREADY        (s02_wready),
        .S02_AXI_BID           (),
        .S02_AXI_BRESP         (s02_bresp),
        .S02_AXI_BVALID        (s02_bvalid),
        .S02_AXI_BREADY        (s02_bready),
        .S02_AXI_ARID          (1'b0),
        .S02_AXI_ARADDR        (s02_araddr),
        .S02_AXI_ARLEN         (s02_arlen),
        .S02_AXI_ARSIZE        (s02_arsize),
        .S02_AXI_ARBURST       (s02_arburst),
        .S02_AXI_ARLOCK        (1'b0),
        .S02_AXI_ARCACHE       (4'b0000),
        .S02_AXI_ARPROT        (3'b000),
        .S02_AXI_ARQOS         (4'b0000),
        .S02_AXI_ARVALID       (s02_arvalid),
        .S02_AXI_ARREADY       (s02_arready),
        .S02_AXI_RID           (),
        .S02_AXI_RDATA         (s02_rdata),
        .S02_AXI_RRESP         (s02_rresp),
        .S02_AXI_RLAST         (s02_rlast),
        .S02_AXI_RVALID        (s02_rvalid),
        .S02_AXI_RREADY        (s02_rready),
        .S03_AXI_ARESET_OUT_N  (),
        .S03_AXI_ACLK          (cpu_clk),
        .S03_AXI_AWID          (1'b0),
        .S03_AXI_AWADDR        (32'b0),
        .S03_AXI_AWLEN         (8'b0),
        .S03_AXI_AWSIZE        (3'b010),
        .S03_AXI_AWBURST       (2'b01),
        .S03_AXI_AWLOCK        (1'b0),
        .S03_AXI_AWCACHE       (4'b0000),
        .S03_AXI_AWPROT        (3'b000),
        .S03_AXI_AWQOS         (4'b0000),
        .S03_AXI_AWVALID       (1'b0),
        .S03_AXI_AWREADY       (),
        .S03_AXI_WDATA         (32'b0),
        .S03_AXI_WSTRB         (4'b0),
        .S03_AXI_WLAST         (1'b0),
        .S03_AXI_WVALID        (1'b0),
        .S03_AXI_WREADY        (),
        .S03_AXI_BID           (),
        .S03_AXI_BRESP         (),
        .S03_AXI_BVALID        (),
        .S03_AXI_BREADY        (1'b0),
        .S03_AXI_ARID          (1'b0),
        .S03_AXI_ARADDR        (s03_araddr),
        .S03_AXI_ARLEN         (8'b0),
        .S03_AXI_ARSIZE        (s03_arsize),
        .S03_AXI_ARBURST       (2'b01),
        .S03_AXI_ARLOCK        (1'b0),
        .S03_AXI_ARCACHE       (4'b0000),
        .S03_AXI_ARPROT        (s03_arprot),
        .S03_AXI_ARQOS         (4'b0000),
        .S03_AXI_ARVALID       (s03_arvalid),
        .S03_AXI_ARREADY       (s03_arready),
        .S03_AXI_RID           (),
        .S03_AXI_RDATA         (s03_rdata),
        .S03_AXI_RRESP         (s03_rresp),
        .S03_AXI_RLAST         (),
        .S03_AXI_RVALID        (s03_rvalid),
        .S03_AXI_RREADY        (s03_rready),
        .M00_AXI_ARESET_OUT_N    (),
        .M00_AXI_ACLK            (ui_clk),
        .M00_AXI_AWID            (m00_awid),
        .M00_AXI_AWADDR          (m00_awaddr),
        .M00_AXI_AWLEN           (m00_awlen),
        .M00_AXI_AWSIZE          (m00_awsize),
        .M00_AXI_AWBURST         (m00_awburst),
        .M00_AXI_AWLOCK          (m00_awlock),
        .M00_AXI_AWCACHE         (m00_awcache),
        .M00_AXI_AWPROT          (m00_awprot),
        .M00_AXI_AWQOS           (m00_awqos),
        .M00_AXI_AWVALID         (m00_awvalid),
        .M00_AXI_AWREADY         (m00_awready),
        .M00_AXI_WDATA           (m00_wdata),
        .M00_AXI_WSTRB           (m00_wstrb),
        .M00_AXI_WLAST           (m00_wlast),
        .M00_AXI_WVALID          (m00_wvalid),
        .M00_AXI_WREADY          (m00_wready),
        .M00_AXI_BID             (m00_write_id),
        .M00_AXI_BRESP           (m00_bresp),
        .M00_AXI_BVALID          (m00_bvalid),
        .M00_AXI_BREADY          (m00_bready),
        .M00_AXI_ARID            (m00_arid),
        .M00_AXI_ARADDR          (m00_araddr),
        .M00_AXI_ARLEN           (m00_arlen),
        .M00_AXI_ARSIZE          (m00_arsize),
        .M00_AXI_ARBURST         (m00_arburst),
        .M00_AXI_ARLOCK          (m00_arlock),
        .M00_AXI_ARCACHE         (m00_arcache),
        .M00_AXI_ARPROT          (m00_arprot),
        .M00_AXI_ARQOS           (m00_arqos),
        .M00_AXI_ARVALID         (m00_arvalid),
        .M00_AXI_ARREADY         (m00_arready),
        .M00_AXI_RID             (m00_read_id),
        .M00_AXI_RDATA           (m00_rdata),
        .M00_AXI_RRESP           (m00_rresp),
        .M00_AXI_RLAST           (m00_rlast),
        .M00_AXI_RVALID          (m00_rvalid),
        .M00_AXI_RREADY          (m00_rready)
    );

    mig_7series_0 u_mig (
        .ddr2_addr           (ddr2_addr),
        .ddr2_ba             (ddr2_ba),
        .ddr2_ras_n          (ddr2_ras_n),
        .ddr2_cas_n          (ddr2_cas_n),
        .ddr2_we_n           (ddr2_we_n),
        .ddr2_ck_p           (ddr2_ck_p),
        .ddr2_ck_n           (ddr2_ck_n),
        .ddr2_cke            (ddr2_cke),
        .ddr2_cs_n           (ddr2_cs_n),
        .ddr2_dm             (ddr2_dm),
        .ddr2_odt            (ddr2_odt),
        .ddr2_dq             (ddr2_dq),
        .ddr2_dqs_p          (ddr2_dqs_p),
        .ddr2_dqs_n          (ddr2_dqs_n),
        .init_calib_complete (init_calib_complete),
        .ui_clk              (ui_clk),
        .ui_clk_sync_rst     (ui_clk_sync_rst),
        .ui_addn_clk_0       (),
        .ui_addn_clk_1       (),
        .ui_addn_clk_2       (),
        .ui_addn_clk_3       (),
        .ui_addn_clk_4       (),
        .mmcm_locked         (),
        .aresetn             (~ui_clk_sync_rst),
        .app_sr_req          (1'b0),
        .app_ref_req         (1'b0),
        .app_zq_req          (1'b0),
        .app_sr_active       (),
        .app_ref_ack         (),
        .app_zq_ack          (),
        .s_axi_awid          (m00_awid[0]),
        .s_axi_awaddr        (m00_awaddr[26:0]),
        .s_axi_awlen         (m00_awlen),
        .s_axi_awsize        (m00_awsize),
        .s_axi_awburst       (m00_awburst),
        .s_axi_awlock        (m00_awlock),
        .s_axi_awcache       (m00_awcache),
        .s_axi_awprot        (m00_awprot),
        .s_axi_awqos         (m00_awqos),
        .s_axi_awvalid       (m00_awvalid && !m00_write_pending),
        .s_axi_awready       (mig_awready),
        .s_axi_wdata         (m00_wdata),
        .s_axi_wstrb         (m00_wstrb),
        .s_axi_wlast         (m00_wlast),
        .s_axi_wvalid        (m00_wvalid),
        .s_axi_wready        (m00_wready),
        .s_axi_bid           (mig_bid),
        .s_axi_bresp         (m00_bresp),
        .s_axi_bvalid        (m00_bvalid),
        .s_axi_bready        (m00_bready),
        .s_axi_arid          (m00_arid[0]),
        .s_axi_araddr        (m00_araddr[26:0]),
        .s_axi_arlen         (m00_arlen),
        .s_axi_arsize        (m00_arsize),
        .s_axi_arburst       (m00_arburst),
        .s_axi_arlock        (m00_arlock),
        .s_axi_arcache       (m00_arcache),
        .s_axi_arprot        (m00_arprot),
        .s_axi_arqos         (m00_arqos),
        .s_axi_arvalid       (m00_arvalid && !m00_read_pending),
        .s_axi_arready       (mig_arready),
        .s_axi_rid           (mig_rid),
        .s_axi_rdata         (m00_rdata),
        .s_axi_rresp         (m00_rresp),
        .s_axi_rlast         (m00_rlast),
        .s_axi_rvalid        (m00_rvalid),
        .s_axi_rready        (m00_rready),
        .sys_clk_i           (ddr_clk),
        // The Digilent MIG project configures this input as active-low.
        .sys_rst             (sys_rst_n)
    );

    // Calibration is asynchronous to the CPU.  Software polls this stable,
    // synchronized status bit before issuing any DDR request.
    (* ASYNC_REG = "TRUE" *) reg calib_meta;
    (* ASYNC_REG = "TRUE" *) reg calib_sync;

    always @(posedge cpu_clk or negedge sys_rst_n) begin
        if (!sys_rst_n) begin
            calib_meta <= 1'b0;
            calib_sync <= 1'b0;
        end else begin
            calib_meta <= init_calib_complete;
            calib_sync <= calib_meta;
        end
    end

    assign calib_done = calib_sync;
endmodule
