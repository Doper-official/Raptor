package apps;

import com.raptor.natives.RaptorNative;

public class Main {
    public static void main(String[] args) {
        try(RaptorNative raptor = RaptorNative.load()){
            raptor.run();
        }
    }
}
