module qspi_spi_master (
    input  wire        clk,
    input  wire        rst_n,

    input  wire        control_write,
    input  wire        data_write,
    input  wire        rate_write,
    input  wire [31:0] write_data,
    input  wire [3:0]  read_select,

    input  wire        miso,
    output wire        mosi,
    output reg         sck,
    output reg         cs_n,

    output wire [31:0] read_data
);
    reg        busy;
    reg [7:0]  tx_shift;
    reg [7:0]  rx_shift;
    reg [7:0]  rx_data;
    reg [2:0]  bit_index;
    reg [15:0] clock_divider;
    reg [15:0] divider_count;

    assign mosi = tx_shift[7];

    assign read_data =
        (read_select == 4'h0) ? {31'b0, cs_n} :
        (read_select == 4'h4) ? {24'b0, rx_data} :
        (read_select == 4'h8) ? {30'b0, cs_n, busy} :
        (read_select == 4'hc) ? {16'b0, clock_divider} : 32'b0;

    // SPI mode 0: SCK idles low, MISO is sampled on rising edges and MOSI
    // advances on falling edges. SCK = clk / (2 * (clock_divider + 1)).
    always @(posedge clk) begin
        if (!rst_n) begin
            busy          <= 1'b0;
            tx_shift      <= 8'hff;
            rx_shift      <= 8'h00;
            rx_data       <= 8'h00;
            bit_index     <= 3'd0;
            clock_divider <= 16'd1;
            divider_count <= 16'd0;
            sck            <= 1'b0;
            cs_n           <= 1'b1;
        end else begin
            if (control_write && !busy)
                cs_n <= write_data[0];
            if (rate_write && !busy)
                clock_divider <= write_data[15:0];

            if (data_write && !busy) begin
                busy          <= 1'b1;
                tx_shift      <= write_data[7:0];
                rx_shift      <= 8'h00;
                bit_index     <= 3'd0;
                divider_count <= 16'd0;
                sck            <= 1'b0;
            end else if (busy) begin
                if (divider_count >= clock_divider) begin
                    divider_count <= 16'd0;

                    if (!sck) begin
                        sck      <= 1'b1;
                        rx_shift <= {rx_shift[6:0], miso};
                    end else begin
                        sck      <= 1'b0;
                        tx_shift <= {tx_shift[6:0], 1'b0};

                        if (bit_index == 3'd7) begin
                            busy      <= 1'b0;
                            rx_data   <= rx_shift;
                            bit_index <= 3'd0;
                        end else begin
                            bit_index <= bit_index + 1'b1;
                        end
                    end
                end else begin
                    divider_count <= divider_count + 1'b1;
                end
            end
        end
    end

endmodule
