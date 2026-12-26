// 1 KiB direct-mapped read-only instruction cache for DDR execution.
// 64 lines x 16 bytes. The first implementation refills with four single-word
// AXI4-Lite reads, matching the proven D-Cache bus path. Software must assert
// invalidate after writing or relocating executable code in DDR.
module icache (
    input  wire        clk,
    input  wire        rst_n,
    input  wire        invalidate,

    input  wire        req,
    input  wire [31:0] req_addr,
    output wire        req_ready,
    output wire [31:0] req_rdata,

    output wire [31:0] m_axi_araddr,
    output wire [2:0]  m_axi_arprot,
    output wire [2:0]  m_axi_arsize,
    output wire        m_axi_arvalid,
    input  wire        m_axi_arready,
    input  wire [31:0] m_axi_rdata,
    input  wire [1:0]  m_axi_rresp,
    input  wire        m_axi_rvalid,
    output wire        m_axi_rready,

    output reg  [15:0] hit_count,
    output reg  [15:0] miss_count
);
    localparam [2:0] STATE_IDLE        = 3'd0;
    localparam [2:0] STATE_REFILL_REQ  = 3'd1;
    localparam [2:0] STATE_REFILL_WAIT = 3'd2;
    localparam [2:0] STATE_READ_FINISH = 3'd3;
    localparam [2:0] STATE_DONE        = 3'd4;

    reg [2:0]  state;
    reg [31:0] saved_addr;
    reg [1:0]  refill_word;
    reg [31:0] read_result;

    reg [31:0] data_memory [0:255];
    reg [21:0] tag_memory [0:63];
    reg [63:0] valid;

    wire [5:0] line_index = saved_addr[9:4];
    wire [7:0] data_index = {saved_addr[9:4], saved_addr[3:2]};
    wire [31:0] cached_word = data_memory[data_index];
    wire cache_hit = valid[line_index] &&
                     (tag_memory[line_index] == saved_addr[31:10]);

    wire mem_req = (state == STATE_REFILL_REQ);
    wire [31:0] mem_req_addr =
        {saved_addr[31:4], 4'b0000} + {28'b0, refill_word, 2'b00};
    wire mem_req_ready;
    wire [31:0] mem_req_rdata;

    assign req_ready = (state == STATE_DONE);
    assign req_rdata = read_result;

    axi4_lite_master u_icache_master (
        .clk           (clk),
        .rst_n         (rst_n),
        .req           (mem_req),
        .req_write     (1'b0),
        .req_addr      (mem_req_addr),
        .req_wdata     (32'b0),
        .req_op        (3'b010),
        .req_ready     (mem_req_ready),
        .req_rdata     (mem_req_rdata),
        .m_axi_awaddr  (),
        .m_axi_awprot  (),
        .m_axi_awsize  (),
        .m_axi_awvalid (),
        .m_axi_awready (1'b0),
        .m_axi_wdata   (),
        .m_axi_wstrb   (),
        .m_axi_wvalid  (),
        .m_axi_wready  (1'b0),
        .m_axi_bresp   (2'b00),
        .m_axi_bvalid  (1'b0),
        .m_axi_bready  (),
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

    // Keep the cache arrays out of the reset process so Vivado can infer RAM.
    always @(posedge clk) begin
        if (state == STATE_REFILL_WAIT && mem_req_ready) begin
            data_memory[{line_index, refill_word}] <= mem_req_rdata;
            if (refill_word == 2'd3)
                tag_memory[line_index] <= saved_addr[31:10];
        end
    end

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state        <= STATE_IDLE;
            saved_addr   <= 32'b0;
            refill_word  <= 2'b0;
            read_result  <= 32'b0;
            valid        <= 64'b0;
            hit_count    <= 16'b0;
            miss_count   <= 16'b0;
        end else begin
            case (state)
                STATE_IDLE: begin
                    if (req) begin
                        saved_addr  <= req_addr;
                        refill_word <= 2'b0;
                        if (valid[req_addr[9:4]] &&
                            tag_memory[req_addr[9:4]] == req_addr[31:10]) begin
                            hit_count <= hit_count + 1'b1;
                            state <= STATE_READ_FINISH;
                        end else begin
                            valid[req_addr[9:4]] <= 1'b0;
                            miss_count <= miss_count + 1'b1;
                            state <= STATE_REFILL_REQ;
                        end
                    end
                end

                STATE_REFILL_REQ: begin
                    state <= STATE_REFILL_WAIT;
                end

                STATE_REFILL_WAIT: begin
                    if (mem_req_ready) begin
                        if (refill_word == 2'd3) begin
                            valid[line_index] <= 1'b1;
                            state <= STATE_READ_FINISH;
                        end else begin
                            refill_word <= refill_word + 1'b1;
                            state <= STATE_REFILL_REQ;
                        end
                    end
                end

                STATE_READ_FINISH: begin
                    read_result <= cached_word;
                    state <= STATE_DONE;
                end

                default: begin
                    // DONE spans the CPU falling edge, which consumes the word.
                    state <= STATE_IDLE;
                end
            endcase

            if (invalidate)
                valid <= 64'b0;
        end
    end
endmodule
