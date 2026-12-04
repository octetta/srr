defmodule SRR.WireTest do
  use ExUnit.Case

  alias SRR.Wire

  @vectors_path Path.expand("../../../tests/vectors.json", __DIR__)

  test "CRC-16-CCITT canonical vector" do
    assert Wire.crc16("123456789") == 0x29B1
  end

  test "matches golden vectors in tests/vectors.json for full and compact profiles" do
    vectors = @vectors_path |> File.read!() |> JSON.decode!()
    msg_atom = %{2 => :request, 3 => :reply, 4 => :error, 5 => :pulse}

    for v <- vectors do
      profile = String.to_existing_atom(v["profile"])
      type = Map.fetch!(msg_atom, v["msg_type"])
      payload = Base.decode16!(v["payload_hex"], case: :mixed)
      expected_wire = Base.decode16!(v["wire_hex"], case: :mixed)

      encoded =
        Wire.encode_frame(type, v["service_id"], v["operation_id"], v["trans_id"], payload,
          profile: profile,
          flags: v["flags"],
          session_id: v["session_id"]
        )

      assert encoded == expected_wire
      assert byte_size(encoded) == v["wire_bytes"]

      packet = binary_part(encoded, 0, byte_size(encoded) - 1)
      {:ok, decoded} = Wire.decode_frame(packet)
      assert decoded.profile == profile
      assert decoded.type == type
      assert decoded.flags == v["flags"]
      assert decoded.payload == payload
    end
  end
end
