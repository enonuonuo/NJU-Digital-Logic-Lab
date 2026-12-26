module keyboard_event(
    input  wire       clk,
    input  wire       rst_n,
    input  wire       ps2_clk,
    input  wire       ps2_data,

    output reg        key_event,
    output reg  [2:0] key_type,
    output reg  [7:0] key_ascii
);

    localparam KEY_CHAR      = 3'd0;
    localparam KEY_ENTER     = 3'd1;
    localparam KEY_BACKSPACE = 3'd2;
    localparam KEY_LEFT      = 3'd3;
    localparam KEY_UP        = 3'd4;
    localparam KEY_RIGHT     = 3'd5;
    localparam KEY_DOWN      = 3'd6;
    localparam KEY_ESCAPE    = 3'd7;

    wire [7:0] keydata;
    wire       ready;
    wire       overflow;
    reg        nextdata_n;

    reg        break_pending;
    reg        extended_pending;

    reg        left_shift;
    reg        right_shift;
    reg        caps_lock;
    reg        caps_down;

    reg        ascii_pending;
    wire [7:0] base_ascii;

    wire       shift_down;
    wire [7:0] ascii_show;

    assign shift_down = left_shift | right_shift;

    ps2_keyboard u_ps2_keyboard (
        .clk        (clk),
        .clrn       (rst_n),
        .ps2_clk    (ps2_clk),
        .ps2_data   (ps2_data),
        .data       (keydata),
        .ready      (ready),
        .nextdata_n (nextdata_n),
        .overflow   (overflow)
    );

    scancode_rom u_scancode_rom (
        .clka  (clk),
        .addra (keydata),
        .douta (base_ascii)
    );

    function [7:0] shift_map;
        input [7:0] c;
        begin
            case (c)
                8'h31: shift_map = 8'h21; // 1 -> !
                8'h32: shift_map = 8'h40; // 2 -> @
                8'h33: shift_map = 8'h23; // 3 -> #
                8'h34: shift_map = 8'h24; // 4 -> $
                8'h35: shift_map = 8'h25; // 5 -> %
                8'h36: shift_map = 8'h5e; // 6 -> ^
                8'h37: shift_map = 8'h26; // 7 -> &
                8'h38: shift_map = 8'h2a; // 8 -> *
                8'h39: shift_map = 8'h28; // 9 -> (
                8'h30: shift_map = 8'h29; // 0 -> )

                8'h2c: shift_map = 8'h3c; // , -> <
                8'h2e: shift_map = 8'h3e; // . -> >
                8'h2f: shift_map = 8'h3f; // / -> ?
                8'h3b: shift_map = 8'h3a; // ; -> :
                8'h27: shift_map = 8'h22; // ' -> "
                8'h5b: shift_map = 8'h7b; // [ -> {
                8'h5d: shift_map = 8'h7d; // ] -> }
                8'h2d: shift_map = 8'h5f; // - -> _
                8'h3d: shift_map = 8'h2b; // = -> +
                8'h5c: shift_map = 8'h7c; // \ -> |
                8'h60: shift_map = 8'h7e; // ` -> ~

                default: shift_map = c;
            endcase
        end
    endfunction

    // 锟斤拷母锟斤拷Caps Lock 锟斤拷 Shift 锟斤拷锟?
    // 锟斤拷锟斤拷锟街凤拷锟斤拷Shift 锟斤拷锟斤拷时锟斤拷锟斤拷 shift_map
    assign ascii_show =
        (base_ascii >= 8'h61 && base_ascii <= 8'h7a) ?
            ((caps_lock ^ shift_down) ?
                (base_ascii - 8'h20) : base_ascii) :
            (shift_down ? shift_map(base_ascii) : base_ascii);

    always @(posedge clk) begin
        if (!rst_n) begin
            nextdata_n       <= 1'b1;
            break_pending    <= 1'b0;
            extended_pending <= 1'b0;

            left_shift       <= 1'b0;
            right_shift      <= 1'b0;
            caps_lock        <= 1'b0;
            caps_down        <= 1'b0;

            ascii_pending    <= 1'b0;

            key_event        <= 1'b0;
            key_type         <= KEY_CHAR;
            key_ascii        <= 8'h00;
        end else begin
            // 默锟斤拷没锟斤拷锟铰硷拷锟斤拷只锟斤拷锟斤拷锟斤拷锟解到锟斤拷锟斤拷时锟斤拷锟斤拷锟斤拷一锟斤拷锟斤拷锟斤拷
            key_event <= 1'b0;

            // 锟斤拷一锟斤拷锟秸碉拷锟斤拷通扫锟斤拷锟诫，锟斤拷锟斤拷 base_ascii 锟斤拷锟斤拷效
            if (ascii_pending) begin
                ascii_pending <= 1'b0;

                // 扫锟斤拷锟斤拷锟斤拷胁锟斤拷纱锟接★拷募锟酵拷锟斤拷锟斤拷锟? 00锟斤拷直锟接猴拷锟斤拷
                if (base_ascii != 8'h00) begin
                    key_event <= 1'b1;
                    key_type  <= KEY_CHAR;
                    key_ascii <= ascii_show;
                end
            end

            // PS/2 FIFO 锟斤拷取锟斤拷锟斤拷
            if (!nextdata_n) begin
                nextdata_n <= 1'b1;
            end else if (ready) begin
                nextdata_n <= 1'b0;

                if (keydata == 8'hf0) begin
                    // 锟斤拷锟斤拷一锟斤拷锟街节憋拷示锟斤拷锟斤拷锟酵凤拷
                    break_pending <= 1'b1;
                end else if (keydata == 8'he0) begin
                    // 锟斤拷锟斤拷一锟斤拷锟街斤拷为锟斤拷展扫锟斤拷锟斤拷
                    extended_pending <= 1'b1;
                end else if (break_pending) begin
                    if (!extended_pending) begin
                        case (keydata)
                            8'h12: left_shift  <= 1'b0;
                            8'h59: right_shift <= 1'b0;
                            8'h58: caps_down   <= 1'b0;
                            default: begin end
                        endcase
                    end

                    break_pending    <= 1'b0;
                    extended_pending <= 1'b0;
                end else if (extended_pending) begin
                    case (keydata)
                        8'h6b: begin // Left arrow
                            key_event <= 1'b1;
                            key_type  <= KEY_LEFT;
                        end

                        8'h75: begin // Up arrow
                            key_event <= 1'b1;
                            key_type  <= KEY_UP;
                        end

                        8'h74: begin // Right arrow
                            key_event <= 1'b1;
                            key_type  <= KEY_RIGHT;
                        end

                        8'h72: begin // Down arrow
                            key_event <= 1'b1;
                            key_type  <= KEY_DOWN;
                        end

                        default: begin
                        end
                    endcase

                    extended_pending <= 1'b0;
                end else begin
                    case (keydata)
                        8'h12: begin // Left Shift
                            left_shift <= 1'b1;
                        end

                        8'h59: begin // Right Shift
                            right_shift <= 1'b1;
                        end

                        8'h58: begin // Caps Lock
                            if (!caps_down)
                                caps_lock <= ~caps_lock;

                            caps_down <= 1'b1;
                        end

                        8'h0d: begin // Tab: deliver ASCII HT without widening FIFO
                            key_event <= 1'b1;
                            key_type  <= KEY_CHAR;
                            key_ascii <= 8'h09;
                        end

                        8'h5a: begin // Enter
                            key_event <= 1'b1;
                            key_type  <= KEY_ENTER;
                        end

                        8'h66: begin // BackSpace
                            key_event <= 1'b1;
                            key_type  <= KEY_BACKSPACE;
                        end

                        8'h76: begin // Escape
                            key_event <= 1'b1;
                            key_type  <= KEY_ESCAPE;
                        end

                        // Numeric keypad navigation keys, without E0 prefix
                        8'h6b: begin // Keypad 4 -> Left
                            key_event <= 1'b1;
                            key_type  <= KEY_LEFT;
                        end

                        8'h75: begin // Keypad 8 -> Up
                            key_event <= 1'b1;
                            key_type  <= KEY_UP;
                        end

                        8'h74: begin // Keypad 6 -> Right
                            key_event <= 1'b1;
                            key_type  <= KEY_RIGHT;
                        end

                        8'h72: begin // Keypad 2 -> Down
                            key_event <= 1'b1;
                            key_type  <= KEY_DOWN;
                        end

                        default: begin
                            ascii_pending <= 1'b1;
                        end
                    endcase
                end
            end
        end
    end

endmodule

//standard ps2 interface, you can keep this
module ps2_keyboard(clk,clrn,ps2_clk,ps2_data,data,ready,nextdata_n,overflow);
    input clk,clrn,ps2_clk,ps2_data;
	 input nextdata_n;
    output [7:0] data;
    output reg ready;
    output reg overflow;     // fifo overflow  
    // internal signal, for test
    reg [9:0] buffer;        // ps2_data bits
    reg [7:0] fifo[7:0];     // data fifo
	 reg [2:0] w_ptr,r_ptr;   // fifo write and read pointers	
    reg [3:0] count;  // count ps2_data bits
    // detect falling edge of ps2_clk
    reg [2:0] ps2_clk_sync;
    
    always @(posedge clk) begin
        ps2_clk_sync <=  {ps2_clk_sync[1:0],ps2_clk};
    end

    wire sampling = ps2_clk_sync[2] & ~ps2_clk_sync[1];
    
    always @(posedge clk) begin
        if (clrn == 0) begin // reset 
            count <= 0; w_ptr <= 0; r_ptr <= 0; overflow <= 0; ready<= 0;
        end 
		else if (sampling) begin
            if (count == 4'd10) begin
                if ((buffer[0] == 0) &&  // start bit
                    (ps2_data)       &&  // stop bit
                    (^buffer[9:1])) begin      // odd  parity
                    fifo[w_ptr] <= buffer[8:1];  // kbd scan code
                    w_ptr <= w_ptr+3'b1;
                    ready <= 1'b1;
                    overflow <= overflow | (r_ptr == (w_ptr + 3'b1));
                end
                count <= 0;     // for next
            end else begin
                buffer[count] <= ps2_data;  // store ps2_data 
                count <= count + 3'b1;
            end      
        end
        if ( ready ) begin // read to output next data
				if(nextdata_n == 1'b0) //read next data
				begin
				   r_ptr <= r_ptr + 3'b1; 
					if(w_ptr==(r_ptr+1'b1)) //empty
					     ready <= 1'b0;
				end           
        end
    end

    assign data = fifo[r_ptr];
endmodule